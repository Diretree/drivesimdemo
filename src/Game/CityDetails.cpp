#include "Game.h"
#include "Boulevard.h"
#include "RoadNetwork.h"
#include "Vegetation.h"

#include <Engine/Assets/MeshFactory.h>
#include <Engine/Assets/MeshIO.h>
#include <Engine/Audio/SoundFrame.h>
#include <Engine/Core/Log.h>

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <random>
#include <string_view>

namespace game {
namespace {
using namespace DirectX;
using dsim::Surface;

// Размеры и отступы ниже — художественные допущения в метрах.
// Дальний LOD — сама оболочка с процедурными окнами. Вблизи
// добавляем группы деталей, переключаемые целиком для каждого дома.
constexpr float kFacadeRange = 320.0f;
constexpr float kBalconyRange = 135.0f;
constexpr float kWindowRange = 78.0f;
constexpr XMFLOAT4 kSteel {0.085f, 0.105f, 0.125f, 1};
constexpr XMFLOAT4 kConcrete {0.66f, 0.64f, 0.56f, 1};
constexpr XMFLOAT4 kPlinth {0.5f, 0.5f, 0.5f, -2}; // отдельный бетонный элемент kUtility
constexpr XMFLOAT4 kWood {0.48f, 0.21f, 0.075f, 1};

// Локальная система фасада, скамьи или фонаря. Сначала задаём габариты
// детали и сдвиг внутри модели, потом поворачиваем и переносим модель целиком.
struct Assembly
{
    std::vector<RenderObject>& objects;
    const dsim::Mesh* box;
    XMMATRIX placement;
    BoundingBox bounds {{0, 0, 0}, {0, 0, 0}};
    bool facade = false;

    void Part(XMFLOAT3 size, XMFLOAT3 center, XMFLOAT4 color, float range,
              Surface surface = Surface::kSolid) const
    {
        const auto world = XMMatrixScaling(size.x, size.y, size.z) *
            XMMatrixTranslation(center.x, center.y, center.z) * placement;
        objects.push_back({box, world, {surface, color}, range, bounds});
        if (facade && center.z < 0) objects.back().facadeDepthRatio = -center.z / size.z;
    }
};

// Собственное начертание для вывесок квартала. Пары цифр — точки (x,y)
// на сетке 6×8 от левого верхнего угла. Пробел начинает новый штрих.
std::string_view Letter(wchar_t c)
{
    switch (c) {
    case L'А': return "083068 1555";
    case L'Б': return "6000085867645303";
    case L'В': return "08005061635404 5465675808";
    case L'Г': return "080060";
    case L'Д': return "0710205067 09076769";
    case L'Е': return "60000868 0454";
    case L'З': return "011050616354246567581807";
    case L'И': return "00086068";
    case L'Й': return "02086268 203140";
    case L'К': return "0008 042460 2468";
    case L'Л': return "0811206068";
    case L'М': return "0800356068";
    case L'Н': return "0008 0464 6068";
    case L'О': return "105061675818070110";
    case L'П': return "08006068";
    case L'Р': return "08005061635404";
    case L'С': return "6150100107185867";
    case L'Т': return "0060 3038";
    case L'У': return "0035 601808";
    case L'Ф': return "3038 115162665616060211";
    case L'Х': return "0068 0860";
    case L'Ч': return "00031464 6068";
    case L'Ш': return "00086860 3038";
    case L'Ы': return "00083847453404 6068";
    case L'Ь': return "00085867655303";
    case L'Я': return "68601001031464 3408";
    case L'№': return "08003830 40506163534340 4565";
    case L'3': return "001060342465675808";
    case L'5': return "6000035364675808";
    default: return {};
    }
}

void AddSign(const Assembly& wall, std::wstring_view text, float width, float y, XMFLOAT4 background,
             bool rooftop = false, XMFLOAT4 ink = {1, 0.96f, 0.84f, 1}, float lettering = 1)
{
    const float advance = rooftop ? 31.f : 9.f;
    const float unit = width * lettering / (advance * static_cast<float>(text.size()) + 3);
    wall.Part({width, 12 * unit / lettering, 0.24f}, {0, y, -0.12f}, background, kFacadeRange);
    float origin = -width * lettering / 2 + (3 + (advance-9)/2) * unit;
    for (wchar_t c : text) {
        auto path = Letter(c);
        while (path.size() >= 4) {
            if (path[2] == ' ') {
                path.remove_prefix(3);
                continue;
            }
            const float dx = float(path[2] - path[0]), dy = float(path[1] - path[3]);
            const float x = origin + (float(path[0] - '0') + dx / 2) * unit;
            const float v = y + (float('4' - path[1]) + dy / 2) * unit;
            const auto world = XMMatrixScaling((std::hypot(dx, dy) + 0.85f) * unit, 1.16f * unit / lettering, 0.06f)
                             * XMMatrixRotationZ(std::atan2(dy, dx))
                             * XMMatrixTranslation(x, v, -0.265f) * wall.placement;
            wall.objects.push_back({wall.box, world, {Surface::kSign, ink},
                                    kFacadeRange, wall.bounds});
            path.remove_prefix(2);
        }
        origin += advance * unit;
    }
}

// Строки каталога хранятся в UTF-8, а рисунок букв использует wchar_t.
std::wstring SignText(const std::string& text)
{
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                          static_cast<int>(text.size()), nullptr, 0);
    if (!count) return {};
    std::wstring result(count, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                        result.data(), count);
    return result;
}

XMFLOAT4 FacadeColor(const XMFLOAT3& color)
{
    return {color.x, color.y, color.z, 1};
}

// Индекс ребра относится к исходному порядку точек в block.json. Положение
// входа, высота и цвет панелей — приближения до сверки с фотографиями.
struct Landmark
{
    uint64_t id;
    size_t edge;
    std::wstring_view label;
    float width;
    XMFLOAT4 color;
};
constexpr Landmark kLandmarks[] = {
    {125747319, 0, L"ВОСХОД", 34, {0.26f, 0.27f, 0.28f, 1}},
    {412535273, 1, L"ФАСОЛЬ", 7, {0.055f, 0.32f, 0.115f, 1}},
    {412281240, 4, L"МАГНИТ", 8, {0.64f, 0.035f, 0.025f, 1}},
    {168318222, 3, L"СБЕРБАНК", 7, {0.025f, 0.28f, 0.15f, 1}},
    {445566122, 3, L"ПОЛИКЛИНИКА", 11, {0.025f, 0.20f, 0.32f, 1}},
    {962938482, 3, L"ФАБРИКА КАЧЕСТВА", 10, {0.42f, 0.085f, 0.035f, 1}},
};

void AddEntrance(const Assembly& wall, float x, bool shop, bool interior = true)
{
    const float width = shop ? 3.6f : 2.1f;
    wall.Part({width, 2.45f, 0.34f}, {x, 1.225f, -0.13f}, kSteel, kFacadeRange);
    wall.Part({width + 1, 0.18f, 1.65f}, {x, 2.55f, -0.77f}, kConcrete, kFacadeRange);
    wall.Part({width + 0.6f, 0.16f, 1.5f}, {x, 0.08f, -0.73f}, kPlinth, kFacadeRange, Surface::kUtility);
    if (!shop) {
        // Лестница, боковой пандус и поручни — типовая входная группа.
        for (int step = 0; step < 3; ++step) {
            const float depth = 2.45f - step * 0.35f;
            const float height = 0.09f + step * 0.09f;
            wall.Part({width + 0.45f, height, depth}, {x, height / 2, -depth / 2},
                      kPlinth, kFacadeRange, Surface::kUtility);
        }
        const Assembly ramp {wall.objects, wall.box,
            XMMatrixRotationX(-0.09f) * XMMatrixTranslation(x + 1.95f, 0.13f, -1.2f) * wall.placement,
            wall.bounds};
        ramp.Part({0.72f, 0.10f, 2.4f}, {0, 0, 0}, kConcrete, kFacadeRange);
        for (float side : {-1.f, 1.f}) {
            const float railX = x + side * 1.25f;
            for (float z : {-2.15f, -0.75f})
                wall.Part({0.07f, 0.92f, 0.07f}, {railX, 0.55f, z}, kSteel, kBalconyRange);
            wall.Part({0.07f, 0.07f, 1.48f}, {railX, 1.01f, -1.45f}, kSteel, kBalconyRange);
            wall.Part({0.14f, 2.48f, 0.14f}, {x + side * 1.42f, 1.24f, -1.32f},
                      kConcrete, kFacadeRange);
        }
        // Металлическое дверное полотно и домофон поверх общего проёма.
        wall.Part({1.82f, 2.17f, 0.07f}, {x, 1.18f, -0.33f}, kSteel, kBalconyRange);
        wall.Part({0.14f, 0.23f, 0.055f}, {x + width * 0.39f, 1.35f, -0.40f},
                  kConcrete, kWindowRange);
    }
    for (float side : {-1.f, 1.f}) {
        // Остекление, ручки и боковые стойки козырька.
        if (shop)
            wall.Part({0.79f, 1.59f, 0.05f}, {x + side * 0.46f, 1.48f, -0.32f},
                      {0.13f, 0.25f, 0.31f, interior ? 1.f : -1.f}, kBalconyRange, Surface::kRibbonGlass);
        wall.Part({0.045f, 0.55f, 0.08f}, {x + side * 0.15f, 1.23f, -0.38f},
                  kConcrete, kBalconyRange);
        if (shop) {
            wall.Part({0.68f, 2.05f, 0.05f}, {x + side * 1.36f, 1.26f, -0.32f},
                      {0.19f, 0.29f, 0.34f, interior ? 1.f : -1.f}, kBalconyRange, Surface::kRibbonGlass);
            wall.Part({0.13f, 2.5f, 0.13f}, {x + side * 1.94f, 1.25f, -1.32f},
                      kPlinth, kFacadeRange, Surface::kUtility);
        }
    }
}

// Локальная ось X идёт вдоль витрин, +Z — от улицы в глубину магазина.
// Треугольники соседних скатов имеют разные нормали вдоль конька.
void AddHip(dsim::Mesh& mesh, XMFLOAT2 center, float width, float depth, float rise)
{
    const bool turn = depth > width;
    const float x = (turn ? depth : width) / 2, z = (turn ? width : depth) / 2;
    const XMFLOAT3 a {-x, 0, -z}, b {x, 0, -z}, c {x, 0, z}, d {-x, 0, z};
    const XMFLOAT3 e {z - x, rise, 0}, f {x - z, rise, 0};
    auto face = [&](XMFLOAT3 p, XMFLOAT3 q, XMFLOAT3 r, bool alongX) {
        const auto origin = XMLoadFloat3(&p);
        const auto n = XMVector3Cross(XMLoadFloat3(&q) - origin, XMLoadFloat3(&r) - origin);
        if (XMVectorGetY(n) <= 0) return; // у квадратной кровли конёк вырождается в точку
        XMFLOAT3 normal;
        XMStoreFloat3(&normal, XMVector3Normalize(n));
        if (turn) normal = {normal.z, normal.y, -normal.x};
        for (auto v : {p, q, r}) {
            const float u = alongX ? v.x : v.z;
            if (turn) v = {v.z, v.y, -v.x};
            v.x += center.x;
            v.z += center.y;
            mesh.GetIndices().push_back(mesh.GetVertexCount());
            mesh.GetVertices().push_back({v, normal, {u, v.y}});
        }
    };
    face(a, e, f, true);  face(a, f, b, true);
    face(b, f, c, false);
    face(c, f, e, true);  face(c, e, d, true);
    face(d, e, a, false);
}

bool AddBankFence(const Assembly& wall, dsim::DriveSimulation* simulation)
{
    // Вдоль парковки, с проходом 5,2 м по центру козырька.
    constexpr XMFLOAT4 kIron {0.17f, 0.21f, 0.22f, 1};
    constexpr float kPanel = 2.4f, kWidth = 4 * kPanel;
    for (float side : {-1.f, 1.f}) {
        const float x = side * (2.6f + kWidth / 2);
        const auto placement = XMMatrixTranslation(x, 0, -2.55f) * wall.placement;
        const Assembly fence {wall.objects, wall.box, placement, wall.bounds};
        for (int i = -2; i <= 2; ++i) {
            const float post = kPanel * i;
            fence.Part({0.09f, 1.48f, 0.09f}, {post, 0.74f, 0}, kIron, kBalconyRange);
            fence.Part({0.14f, 0.07f, 0.14f}, {post, 1.48f, 0}, kSteel, 70);
            if (i == 2) continue;
            for (int j = 1; j < 14; ++j) {
                const float bar = post + j * kPanel / 14;
                fence.Part({0.026f, 1.23f, 0.026f}, {bar, 0.78f, 0}, kIron, 70);
            }
        }
        for (float h : {0.22f, 1.04f, 1.29f})
            fence.Part({kWidth, 0.042f, 0.045f}, {0, h, 0}, kIron, kBalconyRange);
        if (simulation) {
            XMFLOAT3 center;
            XMStoreFloat3(&center, XMVector3TransformCoord(XMVectorSet(0, 0.74f, 0, 1), placement));
            const float yaw = std::atan2(XMVectorGetX(placement.r[2]), XMVectorGetZ(placement.r[2]));
            if (!simulation->AddObstacle(center, {kWidth, 1.48f, 0.09f}, yaw)) return false;
        }
    }
    return true;
}

void AddWindowDetails(const Assembly& wall, float length, float height, int sections, bool brick, bool landmark)
{
    // Размер проёма по ширине масштабируется вместе с UV стены.
    constexpr float kFloor = 3.f;
    const int bays = FacadeBays(length);
    const float bay = length / static_cast<float>(bays);
    const float scale = bay / 3.2f;
    constexpr XMFLOAT4 kFrame {0.73f, 0.72f, 0.67f, 1};
    constexpr XMFLOAT4 kZinc {0.32f, 0.35f, 0.36f, 1};
    const float span = length / static_cast<float>(sections);
    for (int column = 0; column < bays; ++column) {
        const float x = length / 2 - (column + 0.5f) * bay;
        const float fromDoor = std::abs(std::fmod(x + length / 2, span) - span / 2);
        const bool balcony = span >= 14 && std::abs(fromDoor - span * 0.27f) <= bay / 2;
        for (int level = 0; (level + 1) * kFloor <= height; ++level) {
            if (level == 0 && fromDoor < 2.6f) continue;
            const float y = (level + 0.5f) * kFloor;
            // С улицы верхние рамы тоньше пикселя. Оставляем там шейдер
            // и выступающий отлив, у двух ориентиров сохраняем все рамы.
            if (level < 2 || landmark) {
                for (float side : {-1.f, 1.f}) {
                    wall.Part({0.085f, 1.65f, 0.13f}, {x + side * 0.94f * scale, y, -0.06f},
                              brick ? kFrame : kConcrete, kWindowRange);
                }
                wall.Part({1.96f * scale, 0.09f, 0.14f}, {x, y + 0.82f, -0.06f}, kFrame, kWindowRange);
            }
            wall.Part({2.05f * scale, 0.085f, 0.28f}, {x, y - 0.81f, -0.13f}, kZinc, kWindowRange);
            // Разреженная, воспроизводимая расстановка блоков ниже подоконника.
            if (!level || balcony || (column * 13 + level * 7 + column * level) % 5 != 1) continue;
            wall.Part({0.83f, 0.54f, 0.36f}, {x, y - 1.16f, -0.23f},
                      kFrame, 105, Surface::kCondenser);
            for (float side : {-1.f, 1.f})
                wall.Part({0.045f, 0.055f, 0.43f}, {x + side * 0.27f, y - 1.45f, -0.21f},
                          kSteel, 48);
        }
    }
    // Водостоки в простенках, выдерживаем расстояние хотя бы в пять окон.
    for (int column = 1; column < bays; ++column) {
        const float x = length / 2 - column * bay;
        const float fromDoor = std::abs(std::fmod(x + length / 2, span) - span / 2);
        if (fromDoor < 1.7f || (span >= 14 && std::abs(fromDoor - span * 0.27f) < 1.8f)) continue;
        wall.Part({0.115f, height - 0.2f, 0.115f}, {x, height / 2 + 0.1f, -0.105f}, kZinc, 110);
        for (float y = 0.45f; y < height; y += kFloor)
            wall.Part({0.15f, 0.065f, 0.19f}, {x, y, -0.095f}, kSteel, 48);
        column += 4;
    }
}

void AddServiceDoors(const Assembly& wall, float length, bool garages)
{
    const int count = garages ? (std::max)(1, int(length/3.5f)) : 1;
    const float span = length / count;
    const float width = (std::min)(garages ? 3.f : 2.1f, 0.82f*span);
    for (int i = 0; i < count; ++i) {
        const float x = (i+0.5f)*span - length/2;
        wall.Part({width, 2.44f, 0.11f}, {x, 1.24f, -0.06f}, kSteel, kBalconyRange);
        wall.Part({0.045f, 2.4f, 0.04f}, {x, 1.24f, -0.13f}, kConcrete, kWindowRange);
        for (int j = 0; j < 5; ++j)
            wall.Part({width*0.36f, 0.04f, 0.08f}, {x-width*0.24f, 1.7f+j*0.09f, -0.13f},
                      {0.25f, 0.28f, 0.29f, 1}, kWindowRange);
    }
}

void AddPanelRoof(const Assembly& wall, float length, float height, bool highRise, XMFLOAT4 wallColor)
{
    // У панельных домов на Революционной виден технический пояс с продухами.
    const float band = highRise ? 1.6f : 1.05f;
    wall.Part({length, band, 0.36f}, {0, height+band/2, 0}, wallColor, 520);
    wall.Part({length, 0.12f, 0.50f}, {0, height+band, 0}, kSteel, kFacadeRange);
    const int bays = FacadeBays(length);
    for (int i = 0; i < bays; i += 2) {
        const float x = (i+0.5f)*length/bays - length/2;
        wall.Part({0.23f, 0.38f, 0.04f}, {x, height+band*0.55f, -0.20f}, kSteel, 155);
    }
    if (length < 22) return;
    const int boxes = (std::max)(1, int(length/24));
    for (int i = 0; i < boxes; ++i) {
        const float x = (i+0.5f)*length/boxes - length/2;
        wall.Part({3.2f, band+0.85f, 2}, {x, height+(band+0.85f)/2, 3.2f}, kConcrete, 520);
        wall.Part({3.5f, 0.15f, 2.3f}, {x, height+band+0.91f, 3.2f}, kSteel, 520);
        wall.Part({0.06f, 2.1f, 0.06f}, {x+1, height+band+2, 3.2f}, kSteel, 175);
    }
}

// Кулибина, 15 и 17. Оси фасада: X вправо при взгляде с улицы,
// отрицательная Z — от стены к зрителю. Вынос крыльца не зависит от LOD.
Assembly Offset(const Assembly& wall, float x, float y, float z)
{
    return {wall.objects, wall.box, XMMatrixTranslation(x, y, z)*wall.placement, wall.bounds};
}

// Кулибина, 6А: ритм остекления и торговый первый этаж по фотографиям.
// Расстановка торговых входов приблизительная: их точные координаты неизвестны.
void Kulibina6AWall(const Assembly& wall, size_t edge, float length, float height)
{
    constexpr XMFLOAT4 kFrame {0.78f, 0.80f, 0.78f, 1};
    constexpr XMFLOAT4 kGlass {0.20f, 0.30f, 0.36f, -1};
    constexpr XMFLOAT4 kBrickShadow {0.30f, 0.055f, 0.03f, 1};
    constexpr XMFLOAT4 kShopWall {0.67f, 0.67f, 0.63f, 1};
    if (edge == 3 || edge == 7) {
        wall.Part({length, 3, 0.16f}, {0, 1.5f, 0},
                  {0.52f, 0.085f, 0.038f, 1}, 3600, Surface::kUtility);
        return;
    }
    wall.Part({length, 0.18f, 0.28f}, {0, height, 0}, kBrickShadow, kFacadeRange);
    if (length < 8) return;
    // Рамы совпадают с окнами, которые уже рисует шейдер кирпичной стены.
    const int sections = (std::max)(1, static_cast<int>(length / 21));
    AddWindowDetails(wall, length, height, sections, true, true);
    const int groups = (std::max)(1, int(std::round(length / 15.f)));
    const float span = length / groups;
    for (int group = 0; group < groups; ++group) {
        const float center = -length/2 + (group + 0.5f)*span;
        // Витрины и входы обозначают торговые помещения без вымышленных названий.
        wall.Part({span*0.87f, 2.85f, 0.10f}, {center, 1.425f, -0.12f},
                  kShopWall, kFacadeRange);
        AddEntrance(wall, center, true, false);
        for (float side : {-1.f, 1.f}) {
            const float x = center + side*span*0.34f;
            const float width = (std::min)(2.4f, span*0.20f);
            wall.Part({width, 1.7f, 0.08f}, {x, 1.55f, -0.21f},
                      kGlass, kFacadeRange, Surface::kRibbonGlass);
            wall.Part({width+0.1f, 0.08f, 0.14f}, {x, 0.67f, -0.23f},
                      kFrame, kWindowRange);
        }
        wall.Part({(std::min)(4.8f, span*0.5f), 0.48f, 0.12f},
                  {center, 2.80f, -0.23f},
                  group % 2 ? XMFLOAT4{0.20f, 0.27f, 0.28f, 1}
                            : XMFLOAT4{0.55f, 0.045f, 0.035f, 1}, kFacadeRange);
        wall.Part({(std::min)(5.0f, span*0.6f), 0.06f, 1.25f},
                  {center, 0.03f, -0.70f}, kPlinth, kFacadeRange, Surface::kUtility);
    }
}

constexpr XMFLOAT4 kEnamel {0.78f, 0.81f, 0.84f, 1};
constexpr XMFLOAT4 kBlue {0.012f, 0.055f, 0.23f, 1};
constexpr XMFLOAT4 kBrickRed {0.44f, 0.095f, 0.058f, 1};

bool BlockPassage(const Assembly& wall, dsim::DriveSimulation* simulation, XMFLOAT3 center, XMFLOAT3 size)
{
    if (!simulation) return true;
    const auto& m = wall.placement;
    XMStoreFloat3(&center, XMVector3TransformCoord(XMLoadFloat3(&center), m));
    return simulation->AddObstacle(center, size, std::atan2(XMVectorGetX(m.r[2]), XMVectorGetZ(m.r[2])));
}

// Кулибина, 2А: цвета и рисунок фасада по предоставленным фотографиям.
// Задний фасад и точные размеры отдельных секций остаются приближением.
void Kulibina2AWall(const Assembly& wall, size_t edge, float length, float height)
{
    constexpr XMFLOAT4 kTile {0.72f, 0.73f, 0.69f, 1};
    constexpr XMFLOAT4 kYellow {0.72f, 0.73f, 0.43f, 1};
    constexpr XMFLOAT4 kBrown {0.39f, 0.28f, 0.23f, 1};
    constexpr XMFLOAT4 kJoint {0.55f, 0.56f, 0.53f, 1};
    constexpr XMFLOAT4 kGlass {0.19f, 0.27f, 0.30f, 1};
    // Ребро 2 — короткий участок того же продольного фасада, не торец.
    const bool longWall = length > 25 || edge == 2;
    wall.Part({length, height, 0.12f}, {0, height/2, -0.08f}, kTile, kFacadeRange);
    wall.Part({length, 5.8f, 0.06f}, {0, 2.9f, -0.17f}, kBrown, kFacadeRange);

    if (!longWall) {
        // На глухом торце две широкие жёлтые вертикальные полосы.
        for (float x : {-length * 0.22f, length * 0.22f})
            wall.Part({length * 0.17f, height - 8, 0.045f}, {x, height/2 + 1, -0.17f},
                      kYellow, kFacadeRange);
    } else {
        const int bays = (std::max)(2, int(std::round(length / 3.2f)));
        const float bay = length / bays;
        for (int column = 0; column < bays; ++column) {
            const float x = (column + 0.5f) * bay - length/2;
            // Два оконных пролёта чередуются с широкими остеклёнными лоджиями.
            const bool loggia = column % 5 == 1 || column % 5 == 2;
            if (column % 5 == 4)
                wall.Part({bay * 0.92f, height - 6, 0.05f}, {x, (height + 6)/2, -0.17f},
                          kYellow, kFacadeRange);
            if (column % 5 == 0)
                wall.Part({bay * 0.92f, height - 6, 0.05f}, {x, (height + 6)/2, -0.17f},
                          kBrown, kFacadeRange);
            for (int floor = 0; floor < int(height / 3); ++floor) {
                const float y = floor * 3.f;
                const bool entrance = edge == 5 && floor == 0 &&
                    (std::abs(x - length * 0.25f) < bay || std::abs(x + length * 0.25f) < bay);
                if (entrance) continue;
                if (loggia) {
                    wall.Part({bay * 0.94f, 1.65f, 0.08f}, {x, y + 1.75f, -0.25f},
                              kGlass, kFacadeRange, Surface::kRibbonGlass);
                    wall.Part({bay * 0.94f, 0.68f, 0.09f}, {x, y + 0.58f, -0.26f},
                              floor < 2 ? kBrown : kYellow, kFacadeRange);
                    for (int bar = -1; bar <= 1; ++bar)
                        wall.Part({0.055f, 1.7f, 0.1f}, {x + bar * bay * 0.24f, y + 1.75f, -0.31f},
                                  kTile, kBalconyRange);
                } else {
                    wall.Part({bay * 0.55f, 1.35f, 0.08f}, {x, y + 1.75f, -0.25f},
                              kGlass, kFacadeRange, Surface::kRibbonGlass);
                }
            }
        }
        if (edge == 5) {
            for (float x : {-length * 0.25f, length * 0.25f}) {
                wall.Part({3.6f, 2.5f, 0.12f}, {x, 1.25f, -0.24f}, kBrown, kFacadeRange);
                wall.Part({1.35f, 2.1f, 0.10f}, {x - 0.65f, 1.17f, -0.34f}, kSteel, kFacadeRange);
                wall.Part({3.9f, 0.28f, 1.6f}, {x, 2.55f, -0.9f}, kSteel, kFacadeRange);
                for (int step = 0; step < 3; ++step) {
                    const float depth = 2.4f - step * 0.4f;
                    const float h = 0.1f + step * 0.1f;
                    wall.Part({3.3f, h, depth}, {x, h/2, -depth/2}, kConcrete, kFacadeRange);
                }
            }
        }
    }
    for (float y = 3; y < height; y += 3)
        wall.Part({length, 0.07f, 0.06f}, {0, y, -0.20f}, kJoint, kFacadeRange);
    wall.Part({length, 0.22f, 0.22f}, {0, height, 0}, kJoint, kFacadeRange);
}

// Цветные непрозрачные кассеты «Восхода» по фотографиям 2019–2021 гг.
void VoskhodWall(const Assembly& wall, size_t edge, size_t mainWall, float length, float height)
{
    constexpr XMFLOAT4 kPanels[] = {
        {0.72f, 0.73f, 0.71f, 1}, {0.26f, 0.29f, 0.30f, 1},
        {0.85f, 0.35f, 0.09f, 1}, {0.90f, 0.90f, 0.85f, 1},
        {0.53f, 0.55f, 0.54f, 1}, {0.89f, 0.89f, 0.85f, 1},
        {0.80f, 0.31f, 0.07f, 1}, {0.36f, 0.38f, 0.38f, 1}
    };
    const int count = (std::max)(1, static_cast<int>(std::round(length / 1.35f)));
    const float width = length / count;
    for (int j = 0; j < count; ++j) {
        const float x = (j + 0.5f) * width - length / 2;
        wall.Part({width + 0.01f, height, 0.08f}, {x, height / 2, -0.07f},
                  kPanels[(j + edge * 3) % std::size(kPanels)], kFacadeRange);
    }
    wall.Part({length, 0.32f, 0.24f}, {0, height, -0.06f}, kSteel, kFacadeRange);
    if (edge == mainWall && length > 12) {
        const float entrance = -length * 0.32f;
        wall.Part({8.2f, height * 0.76f, 0.13f}, {entrance, height * 0.38f, -0.15f},
                  {0.70f, 0.71f, 0.68f, 1}, kFacadeRange);
        AddEntrance(Offset(wall, entrance, 0, -0.18f), 0, true);
        AddSign(Offset(wall, entrance, 0, -0.20f), L"ВОСХОД", 8.5f, height + 0.35f,
                {0.26f, 0.27f, 0.27f, 1}, false, {0.91f, 0.39f, 0.10f, 1});
    }
}

// Округлый фасад банка повторяет короткие рёбра OSM, без изменения контура.
void BankWall(const Assembly& wall, size_t edge, float length, float height)
{
    constexpr XMFLOAT4 kSilver {0.55f, 0.58f, 0.58f, 1};
    constexpr XMFLOAT4 kGlass {0.15f, 0.25f, 0.23f, 1};
    constexpr XMFLOAT4 kGreen {0.06f, 0.37f, 0.21f, 1};
    wall.Part({length, 0.85f, 0.35f}, {0, height - 0.25f, -0.08f}, kSilver, kFacadeRange);
    wall.Part({length, 0.09f, 0.40f}, {0, height + 0.20f, -0.08f}, kSteel, kFacadeRange);
    if (edge <= 8 && length > 1.2f) {
        wall.Part({length * 0.78f, 1.8f, 0.10f}, {0, 2.45f, -0.16f},
                  kGlass, kFacadeRange, Surface::kRibbonGlass);
        wall.Part({length * 0.83f, 0.09f, 0.14f}, {0, 1.50f, -0.18f}, kSilver, kFacadeRange);
    }
    if (edge == 3) {
        AddEntrance(Offset(wall, 0, 0, -0.16f), 0, true);
        AddSign(Offset(wall, 0, 0, -0.27f), L"СБЕРБАНК", (std::max)(2.5f, length * 1.15f),
                height - 0.22f, {0.86f, 0.88f, 0.84f, 1}, false, kGreen);
    }
}

void MagnitWall(const Assembly& wall, size_t edge, float length, float height)
{
    constexpr XMFLOAT4 kWhite {0.84f, 0.84f, 0.81f, 1};
    constexpr XMFLOAT4 kRed {0.71f, 0.035f, 0.025f, 1};
    wall.Part({length, height, 0.08f}, {0, height / 2, -0.06f}, kWhite, kFacadeRange);
    wall.Part({length, 0.42f, 0.20f}, {0, height - 0.45f, -0.12f}, kRed, kFacadeRange);
    wall.Part({length, 0.28f, 0.15f}, {0, 0.18f, -0.12f}, kRed, kFacadeRange);
    if (edge == 4 && length > 6) {
        AddEntrance(Offset(wall, 0, 0, -0.18f), 0, true);
        AddSign(Offset(wall, 0, 0, -0.25f), L"МАГНИТ", (std::min)(8.f, length * 0.7f),
                height + 0.18f, kWhite, false, kRed);
    }
}

void AddForecourt(const Assembly& wall, float width, float depth, std::vector<Forecourt>& areas,
                  bool school = false)
{
    wall.Part({width, 0.082f, depth}, {0, 0.041f, -depth/2},
              school ? XMFLOAT4{1, 1, 1, -1} : XMFLOAT4{1, 0.8f, 0.7f, 0},
              650, Surface::kPaving);
    const auto a = wall.placement.r[3], d = -wall.placement.r[2];
    areas.push_back({{XMVectorGetX(a), XMVectorGetZ(a)}, {XMVectorGetX(d), XMVectorGetZ(d)}, width, depth, school});
}

void Steps(const Assembly& wall, float width, XMFLOAT4 stone)
{
    for (int i = 0; i < 5; ++i) {
        const float h = 0.22f + i*0.15f, depth = 4.5f-i*0.36f;
        wall.Part({width, h, depth}, {0, h/2, -depth/2}, stone, kFacadeRange);
    }
}

void Handrail(const Assembly& wall, float x)
{
    constexpr XMFLOAT4 kMetal {0.32f, 0.36f, 0.39f, 1};
    for (int i = 0; i <= 4; i += 2)
        wall.Part({0.048f, 0.94f, 0.048f}, {x, 0.68f+0.15f*i, -4.36f+0.36f*i}, kMetal, 125);
    auto rail = Offset(wall, x, 1.45f, -3.64f);
    rail.placement = XMMatrixRotationX(-std::atan2(0.15f, 0.36f)) * rail.placement;
    rail.Part({0.062f, 0.062f, 1.88f}, {0, 0, 0}, kMetal, 125);
}

bool SchoolEntry(const Assembly& entry, dsim::DriveSimulation* simulation,
                 std::vector<Forecourt>& approaches)
{
    // Последние метры на уклоне обочины окрашивает шейдер бульвара.
    AddForecourt(entry, 9.6f, 53.4f, approaches, true);
    entry.Part({19, 0.101f, 19}, {0, 0.0505f, -9.5f}, {1, 0.68f, 0.55f, 0}, 450, Surface::kPaving);
    Steps(entry, 14, kConcrete);
    for (float x : {-6.85f, 6.85f}) Handrail(entry, x);
    // Под глубоким козырьком меньше рассеянного света неба.
    constexpr XMFLOAT4 kShelteredEnamel {0.52f, 0.55f, 0.58f, 1};
    entry.Part({12, 3, 1.8f}, {0, 2.3f, -0.91f}, kShelteredEnamel, kFacadeRange);
    entry.Part({11.8f, 2.35f, 0.14f}, {0, 2.26f, -1.86f}, {0.11f, 0.2f, 0.26f, 10},
               kFacadeRange, Surface::kRibbonGlass);
    for (float x : {-2.6f, 2.6f}) {
        entry.Part({2.25f, 2.61f, 0.18f}, {x, 2.12f, -2}, kShelteredEnamel, 180);
        entry.Part({2.05f, 2.28f, 0.08f}, {x, 2.14f, -2.13f}, {0.065f, 0.12f, 0.16f, 2},
                   180, Surface::kRibbonGlass);
        entry.Part({0.36f, 0.05f, 0.09f}, {x, 1.86f, -2.2f}, kSteel, 80);
    }
    entry.Part({15, 0.28f, 5.7f}, {0, 3.94f, -2.8f}, kEnamel, kFacadeRange);
    for (float x : {-6.6f, -5.9f, 5.9f, 6.6f})
        entry.Part({0.13f, 3.85f, 0.13f}, {x, 1.94f, -5.24f}, kSteel, kFacadeRange);
    AddSign(Offset(entry, 0, 0, -5.65f), L"ГИМНАЗИЯ №35", 15, 4.63f, kEnamel, false, kBlue, 0.78f);
    entry.Part({1.6f, 1.02f, 0.17f}, {-10, 4.13f, -0.15f}, kBlue, 170);
    for (int i = 0; i < 4; ++i)
        entry.Part({1.24f-0.09f*i, 0.048f, 0.04f}, {-10, 4.38f-i*0.15f, -0.25f}, kEnamel, 65);
    // Ворота напротив козырька, далее более низкое секционное ограждение.
    constexpr float kFence = 27;
    constexpr XMFLOAT4 kIron {0.025f, 0.036f, 0.035f, 1};
    for (int i = -10; i < 14; ++i) {
        const float x = 3.f*i + 1.5f;
        const float h = std::abs(x) < 3 ? 2.16f : 1.52f;
        entry.Part({0.10f, h, 0.10f}, {x-1.5f, h/2, -kFence}, kIron, 210);
        for (float y : {0.17f, h-0.09f})
            entry.Part({3, 0.058f, 0.06f}, {x, y, -kFence}, kIron, 210);
        for (int j = 1; j < 15; ++j)
            entry.Part({0.027f, h-0.25f, 0.027f}, {x-1.5f+j*0.2f, h/2+0.04f, -kFence}, kIron, 95);
    }
    entry.Part({0.11f, 1.52f, 0.11f}, {42, 0.76f, -kFence}, kIron, 210);
    entry.Part({0.16f, 7, 0.16f}, {-8.6f, 3.5f, -36}, kSteel, 210);
    entry.Part({0.28f, 0.25f, 0.5f}, {-8.47f, 5.6f, -36.17f}, kEnamel, 100);
    return BlockPassage(entry, simulation, {6, 0.76f, -kFence}, {72, 1.52f, 0.12f});
}

void SchoolWall(const Assembly& wall, size_t i, float length)
{
    const bool rear = i >= 1 && i <= 5;
    const float top = rear ? kSchoolRear : kSchoolFront;
    wall.Part({length, 0.23f, 0.36f}, {0, top, 0}, kSteel, 550);
    if (i == 2 || i == 4) return; // глухие торцы учебного корпуса
    if (i == 8 || i == 10) {
        wall.Part({length, top-1, 0.24f}, {0, top/2, -0.05f}, {1, 1, 1, 2}, 650, Surface::kUtility);
        return;
    }
    const int bays = (std::max)(1, int(std::round(length / 6.3f)));
    const float pitch = length / bays;
    for (int j = 0; j < bays; ++j) {
        const float x = (j+0.5f)*pitch-length/2;
        if (i == 9 && j >= bays-3) {
            wall.Part({pitch, 6.95f, 0.21f}, {x, 4.36f, -0.09f}, {1, 1, 1, 2}, 650, Surface::kUtility);
            continue;
        }
        for (int floor = 0; floor < (rear ? 4 : 2); ++floor) {
            if (i == 9 && floor == 0 && std::abs(x+6) < 6) continue;
            const float y = rear ? 2.1f+3.45f*floor : 1.86f+3.86f*floor;
            const float h = !rear && !floor ? 1.24f : 1.94f;
            const float tint = 0.07f * ((j*7+floor*3)%5);
            wall.Part({pitch-0.24f, h, 0.16f}, {x, y, -0.09f},
                      // Отрицательное число секций отличает классы от витрин.
                      {0.085f+tint, 0.14f+tint, 0.19f+tint, -5}, 780, Surface::kRibbonGlass);
            wall.Part({pitch-0.12f, 0.105f, 0.36f}, {x, y-h/2, -0.16f}, kEnamel, 170);
        }
        if (i == 3 && j%2 == 0)
            wall.Part({0.65f, 0.6f, 4.6f}, {x, top+0.3f, 6}, kSteel, 480);
        if (i == 9 && j%2 == 1) {
            wall.Part({0.78f, 0.95f, 0.8f}, {x, top+0.47f, 4}, kSteel, 440);
            wall.Part({1, 0.09f, 1}, {x, top+0.98f, 4}, kConcrete, 250);
        }
    }
}

bool MallWall(const Assembly& wall, size_t i, float length, dsim::DriveSimulation* simulation,
              std::vector<Forecourt>& approaches)
{
    wall.Part({length, 0.2f, 0.4f}, {0, kMallHeight, 0}, kSteel, 520);
    const bool front = i == 4 || i == 2;
    if (i < 2 || i == 7) {
        wall.Part({length*0.7f, 1.15f, 0.18f}, {0, 5.6f, -0.10f},
                  {0.19f, 0.26f, 0.3f, 12}, 420, Surface::kRibbonGlass);
        if (i == 1) AddServiceDoors(wall, length, false);
        return true;
    }
    const float bays = std::round(length / 1.55f);
    wall.Part({length, 4.35f, 0.56f}, {0, 5.98f, -0.26f}, {0.018f, 0.063f, 0.155f, bays},
              820, Surface::kRibbonGlass);
    for (float h : {3.98f, 7.92f})
        wall.Part({length, 0.39f, 0.15f}, {0, h, -0.56f}, kBlue, 400);
    for (int j = 0; j <= bays; ++j)
        wall.Part({0.092f, 4.6f, 0.22f}, {length*(j/bays-0.5f), 5.99f, -0.65f}, kEnamel, 210);
    if (!front) return true;
    AddForecourt(wall, length, i == 4 ? 19.f : 10.f, approaches);
    Steps(wall, length, {0.44f, 0.29f, 0.21f, 1});
    for (float x : {-length/2+0.3f, length/2-0.3f}) Handrail(wall, x);
    wall.Part({length, 2.88f, 0.24f}, {0, 2.28f, -0.12f}, {0.086f, 0.15f, 0.19f, bays},
              510, Surface::kRibbonGlass);
    const auto storefront = [&](float x, float width, std::wstring_view label, XMFLOAT4 color) {
        const auto entrance = Offset(wall, x, 0.82f, -0.32f);
        AddEntrance(entrance, 0, true);
        AddSign(Offset(wall, x, 0, -0.85f), label, width, 3.96f, color);
    };
    if (i == 2) {
        storefront(0, 8, L"ОПТИКА", {0.13f, 0.048f, 0.032f, 1});
    } else {
        storefront(-14, 8.5f, L"НАРОДНЫЙ", {0.7f, 0.025f, 0.018f, 1});
        storefront(-6, 6.8f, L"АПТЕКА", {0.018f, 0.35f, 0.095f, 1});
        for (float x : {-10.f, -2.2f, -0.65f}) Handrail(wall, x);
        wall.Part({16.2f, 2.9f, 0.35f}, {6.5f, 2.28f, -0.32f}, {0.92f, 0.58f, 0.036f, 1}, 370);
        AddSign(Offset(wall, 6.5f, 0, -0.8f), L"МАГАЗИН ХОРОШИХ НАПИТКОВ", 16.4f, 3.94f, kEnamel, false, kBlue);
        for (float x : {3.8f, 10.4f})
            AddSign(Offset(wall, x, 0, -0.56f), L"НАПИТКИ", 5.3f, 2.4f, kBrickRed);
        // Автомат и наружные блоки по сторонам жёлтой витрины.
        wall.Part({1.32f, 2.25f, 0.88f}, {-0.42f, 1.95f, -0.95f}, {0.02f, 0.26f, 0.63f, 1}, 160);
        wall.Part({0.83f, 0.86f, 0.06f}, {-0.42f, 2.17f, -1.41f}, kSteel, 110);
        for (float x : {-0.85f, 14.f})
            wall.Part({0.89f, 0.62f, 0.55f}, {x, 3.03f, -0.82f}, kEnamel, 160, Surface::kCondenser);
        for (float x : {-10.f, -7.8f, -4.f})
            wall.Part({0.085f, 3.35f, 0.085f}, {x, 9.82f, 1}, kSteel, 230);
        // Световой фонарь над торговым залом и вентиляционные шахты.
        wall.Part({21, 1.65f, 12}, {0, 9, 20}, kBrickRed, 650);
        wall.Part({21.5f, 0.19f, 12.5f}, {0, 9.87f, 20}, kSteel, 650);
        wall.Part({20, 0.76f, 0.18f}, {0, 9.25f, 14}, {0.065f, 0.09f, 0.13f, 17}, 480, Surface::kRibbonGlass);
        for (float x : {-15.f, -11.f, 8.f, 14.f}) {
            wall.Part({0.8f, 1.4f, 0.8f}, {x, 8.9f, 9}, kSteel, 400);
            wall.Part({1.2f, 0.12f, 1.2f}, {x, 9.6f, 9}, kConcrete, 300);
        }
    }
    return BlockPassage(wall, simulation, {0, 0.41f, -2}, {length, 0.82f, 4});
}
} // namespace

bool Game::AddBuildingDetails(const dsim::CityBuilding& building, float height, const dsim::Mesh* box)
{
    using namespace DirectX;
    const auto& ring = building.footprint;
    float area = 0;
    XMFLOAT3 lower {ring[0].x, 0, ring[0].y}, upper {ring[0].x, height, ring[0].y};
    float longest = 0;
    size_t mainWall = 0;
    for (size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        area += a.x * b.y - a.y * b.x;
        lower.x = (std::min)(lower.x, a.x);
        lower.z = (std::min)(lower.z, a.y);
        upper.x = (std::max)(upper.x, a.x);
        upper.z = (std::max)(upper.z, a.y);
        const float length = std::hypot(b.x - a.x, b.y - a.y);
        if (length > longest) {
            mainWall = i;
            longest = length;
        }
    }
    BoundingBox bounds;
    BoundingBox::CreateFromPoints(bounds, XMLoadFloat3(&lower), XMLoadFloat3(&upper));
    if (simulation_) mapBuildings_.push_back({ring, bounds});
    const auto* landmark = std::find_if(std::begin(kLandmarks), std::end(kLandmarks),
        [&](const auto& entry) { return entry.id == building.id; });
    const bool named = landmark != std::end(kLandmarks) && landmark->edge < ring.size();
    if (named) mainWall = landmark->edge;
    const bool pavilion = building.id == 168318434 || building.id == 168318433;
    const bool landmarkHouse = building.id == 1764948 || building.id == 412277092;
    const bool residential = building.kind == "apartments";
    const bool utility = building.kind == "service" || building.kind == "garages";
    const bool shop = pavilion || building.kind == "retail" || building.kind == "commercial" ||
                      building.name == "Сбербанк" || building.name == "Магнит";
    const bool highRise = building.series == "II-60";
    for (size_t i = 0; i < ring.size(); ++i) {
        auto a = ring[i], b = ring[(i + 1) % ring.size()];
        if (area < 0) std::swap(a, b); // наружу всегда смотрит локальная ось -Z
        const float length = std::hypot(b.x - a.x, b.y - a.y);
        if (length < 0.4f) continue;
        const float yaw = std::atan2(a.y - b.y, b.x - a.x);
        const bool school = building.id == kGymnasium35 && ring.size() == 12;
        const bool mall = building.id == kMall15 && ring.size() == 8;
        const Assembly wall { renderObjects_, box, XMMatrixRotationY(yaw) *
            XMMatrixTranslation((a.x + b.x) / 2, 0, (a.y + b.y) / 2), bounds, !school && !mall };
        if (building.id == 412277092) {
            Kulibina2AWall(wall, i, length, height);
            continue;
        }
        if (building.id == 1764948 && ring.size() == 8) {
            Kulibina6AWall(wall, i, length, height);
            continue;
        }
        if ((school && i == 9) || (mall && (i == 4 || i == 2)) ||
            (building.id == 125747319 && i == mainWall)) {
            const size_t index = school ? 0 : !mall ? 1 : i == 4 ? 2 : 3;
            facades_[index] = {
                {(a.x+b.x)/2, (a.y+b.y)/2, length/2, school ? 1.86f : mall ? 2.28f : 1.5f},
                {(b.y-a.y)/length, (a.x-b.x)/length, school ? .17f : mall ? .24f : 0.f, height}
            };
        }
        if (building.id == 125747319) {
            VoskhodWall(wall, i, mainWall, length, height);
            continue;
        }
        if (building.id == 168318222) {
            BankWall(wall, i, length, height);
            if (i == 3 && !AddBankFence(wall, simulation_.get())) return false;
            continue;
        }
        if (building.id == 412281240) {
            MagnitWall(wall, i, length, height);
            continue;
        }
        // Торцы крыльев выходят в арки. Глухая кирпичная кладка до
        // перекрытия, толщина со стороны проезда как у стены PhysX.
        if (building.id == 1764948 && ring.size() == 8 && (i == 3 || i == 7)) {
            wall.Part({length, 3, 0.16f}, {0, 1.5f, 0}, {0.52f, 0.085f, 0.038f, 1},
                      3600, Surface::kUtility);
            continue;
        }
        if (school) {
            SchoolWall(wall, i, length);
            if (i == 9 && !SchoolEntry(Offset(wall, -6, 0, 0), simulation_.get(), forecourts_)) return false;
            continue;
        }
        if (mall) {
            if (!MallWall(wall, i, length, simulation_.get(), forecourts_)) return false;
            continue;
        }
        if (pavilion) {
            constexpr XMFLOAT4 kTrim {0.24f, 0.034f, 0.021f, 1};
            wall.Part({length, 0.18f, 0.24f}, {0, height - 0.06f, 0}, kTrim, kFacadeRange);
            if (i == mainWall) {
                // Глубина торгового зала 7 м, свес 40 см. Задние крылья
                // по выступам двух контуров OSM, с более низким коньком.
                auto roof = std::make_unique<dsim::Mesh>();
                AddHip(*roof, {0, 3.5f}, length + 0.8f, 7.8f, 1.48f);
                if (building.id == 168318434) {
                    AddHip(*roof, {-5.8f, 10.1f}, 7.7f, 10.8f, 1.12f);
                    AddHip(*roof, {6.9f, 7.6f}, 5.3f, 5.2f, 0.84f);
                } else {
                    AddHip(*roof, {6.55f, 10.1f}, 6.8f, 11.1f, 1.12f);
                }
                const auto* mesh = AddMesh(std::move(roof));
                if (!mesh) return false;
                renderObjects_.push_back({mesh, XMMatrixTranslation(0, height + 0.04f, 0) * wall.placement,
                    {Surface::kRoofSheet, {0.62f, 0.064f, 0.036f, 1}}});
                wall.Part({length + 0.8f, 0.15f, 7.8f}, {0, height - 0.035f, 3.5f}, kTrim, 3600);
                wall.Part({length - 7, 0.10f, 0.16f}, {0, height + 1.52f, 3.5f}, kTrim, kFacadeRange);
            }
        } else if (residential && !landmarkHouse) {
            const auto& color = building.facade.wallPrimary;
            const XMFLOAT4 roofColor = building.facade.hasWallPrimary
                ? XMFLOAT4 {color.x, color.y, color.z, 1} : kConcrete;
            AddPanelRoof(wall, length, height, highRise, roofColor);
        } else {
            wall.Part({length, 0.38f, 0.26f}, {0, height + 0.15f, 0}, kConcrete, kFacadeRange);
        }
        if (utility) {
            if (i == mainWall) AddServiceDoors(wall, length, building.kind == "garages");
            continue;
        }
        if (shop && length >= 4) {
            const int bays = FacadeBays(length);
            const bool voskhod = building.id == 125747319;
            const float top = height + (voskhod ? 1.1f : 0.f);
            for (int j = 0; j <= bays; ++j) {
                const float x = length * (float(j)/bays - 0.5f);
                if (i == mainWall && std::abs(x) < 2.1f) continue;
                const bool coloredBand = voskhod && building.facade.hasWallAccent && j < bays;
                const auto& accent = building.facade.wallAccent;
                const XMFLOAT4 color = coloredBand
                    ? XMFLOAT4 {accent.x, accent.y, accent.z, 1} : kConcrete;
                wall.Part({coloredBand ? length / bays * 0.30f : 0.14f, top, 0.32f},
                          {x, top/2, -0.14f}, color, voskhod ? kFacadeRange : 155);
            }
            if (voskhod) {
                for (float y : {3.f, 6.f})
                    wall.Part({length, 0.80f, 0.21f}, {0, y, -0.08f}, kConcrete, kFacadeRange);
                if (i == mainWall) {
                    for (int j = -4; j <= 4; ++j)
                        wall.Part({0.18f, 1.3f, 0.25f}, {j*4.f, height+0.65f, -0.02f}, kSteel, kFacadeRange);
                    wall.Part({34.f, 0.16f, 0.32f}, {0, height+1.1f, 0}, kSteel, kFacadeRange);
                }
            }
        }
        // Галерея: приблизительный ритм витрин по адресным снимкам 2019 года.
        // Контур и коллизия здания остаются исходными; входы не прорезаются.
        const bool gallery = building.id == 125747321 || building.id == 1497243679;
        if (gallery && i == mainWall && length >= 8) {
            const int bays = (std::max)(1, static_cast<int>(length / 5.f));
            const float bay = length / bays;
            const auto glass = XMFLOAT4 {0.19f, 0.29f, 0.30f, 1};
            const auto trim = building.facade.hasWallAccent
                ? FacadeColor(building.facade.wallAccent) : kSteel;
            for (int j = 0; j < bays; ++j) {
                const float x = (j + 0.5f) * bay - length / 2;
                wall.Part({bay * 0.82f, 1.65f, 0.10f}, {x, 1.45f, -0.22f},
                          glass, kFacadeRange, Surface::kRibbonGlass);
                wall.Part({bay * 0.86f, 0.12f, 0.17f}, {x, 0.59f, -0.25f}, trim, kFacadeRange);
                wall.Part({bay * 0.86f, 0.12f, 0.17f}, {x, 2.31f, -0.25f}, trim, kFacadeRange);
            }
            AddEntrance(wall, 0, true);
            const size_t count = building.facade.signs.size();
            for (size_t j = 0; j < count; ++j) {
                const auto& sign = building.facade.signs[j];
                if (sign.side != "street_facing") continue;
                const auto text = SignText(sign.text);
                if (text.empty()) continue;
                const float width = (std::min)(length / static_cast<float>(count) * 0.85f, 12.f);
                const float x = (static_cast<float>(j) + 0.5f) * length / count - length / 2;
                const auto background = sign.hasBackground ? FacadeColor(sign.background) : kConcrete;
                const auto ink = sign.hasLetters ? FacadeColor(sign.letters) : kSteel;
                AddSign(Offset(wall, x, 0, -0.28f), text, width, height - 0.3f, background, false, ink);
            }
            continue;
        }
        if (i == mainWall && named) {
            const bool rooftop = building.id == 125747319;
            const float halfSign = 6 * landmark->width / ((rooftop ? 31.f : 9.f) * landmark->label.size() + 3);
            const float signY = rooftop ? height + 1.1f + halfSign : height < 4
                ? height + halfSign : 2.75f + halfSign;
            std::wstring text(landmark->label);
            XMFLOAT4 background = landmark->color;
            XMFLOAT4 ink = rooftop ? XMFLOAT4 {0.56f, 0.035f, 0.025f, 1}
                                  : XMFLOAT4 {1, 0.96f, 0.84f, 1};
            if (!building.facade.signs.empty()) {
                const auto& sign = building.facade.signs.front();
                const auto catalogText = SignText(sign.text);
                if (sign.side == "street_facing" && !catalogText.empty()) {
                    text = catalogText;
                    if (sign.hasBackground) background = FacadeColor(sign.background);
                    if (sign.hasLetters) ink = FacadeColor(sign.letters);
                }
            }
            AddSign(wall, text, landmark->width, signY, background, rooftop, ink);
            AddEntrance(wall, 0, true);
            if (building.id == 168318222 && !AddBankFence(wall, simulation_.get())) return false;
            // Площадка перед входом; ниже покрытия бульвара и дорожек.
            wall.Part({(std::min)(length, 18.f), 0.06f, 5}, {0, 0.03f, -2.5f},
                      kPlinth, kFacadeRange, Surface::kUtility);
            continue;
        }
        // Секция жилого дома — подъезд и две вертикальные группы балконов.
        const int sections = residential ? (std::max)(1, static_cast<int>(length / (highRise ? 25 : 21))) : 1;
        if (residential && building.facade.hasPlinthColor && building.id != 1764948) {
            wall.Part({length, 0.36f, 0.10f}, {0, 0.18f, -0.05f},
                      FacadeColor(building.facade.plinthColor), kFacadeRange);
        }
        if (!shop && length >= 5)
            AddWindowDetails(wall, length, height, sections, building.id == 1764948, landmarkHouse);
        if (residential && !building.entrances.empty()) {
            for (const auto& entrance : building.entrances) {
                if (entrance.edge != i) continue;
                const float x = ((entrance.point.x - (a.x+b.x)/2) * (b.x-a.x) +
                                 (entrance.point.y - (a.y+b.y)/2) * (b.y-a.y)) / length;
                AddEntrance(wall, x, false);
                for (float side : {-1.f, 1.f})
                    if (!BlockPassage(wall, simulation_.get(), {x + side * 1.42f, 1.24f, -1.32f},
                                      {0.14f, 2.48f, 0.14f})) return false;
                AddApproach(XMMatrixTranslation(x, 0, 0)*wall.placement, box);
            }
        }
        if (length < 8 || (!residential && i != mainWall)) {
            if (i == mainWall && length >= 3 && length < 8) AddServiceDoors(wall, length, false);
            continue;
        }
        const float span = length / static_cast<float>(sections);
        for (int section = 0; section < sections; ++section) {
            const float x = (section + 0.5f) * span - length / 2;
            if ((!residential || building.entrances.empty()) &&
                (!residential || length > 16 || i == mainWall)) {
                AddEntrance(wall, x, shop);
                if (residential) {
                    for (float side : {-1.f, 1.f})
                        if (!BlockPassage(wall, simulation_.get(), {x + side * 1.42f, 1.24f, -1.32f},
                                          {0.14f, 2.48f, 0.14f})) return false;
                    AddApproach(XMMatrixTranslation(x, 0, 0)*wall.placement, box);
                }
            }
            if (!residential || span < 14 || building.facade.balconyPattern == "none") continue;
            for (float side : {-1.0f, 1.0f}) {
                // Сдвигаем плиту к центру ближайшего оконного модуля.
                const float bay = length / static_cast<float>(FacadeBays(length));
                const float target = x + side * span * 0.27f;
                const float center = (std::floor((target + length / 2) / bay) + 0.5f) * bay - length / 2;
                for (float floor = 3; floor + 2.8f <= height; floor += 3) {
                    wall.Part({3.3f, 0.16f, 1.1f}, {center, floor, -0.5f}, kConcrete, kBalconyRange);
                    const XMFLOAT4 panel = building.facade.hasWallAccent
                        ? FacadeColor(building.facade.wallAccent) : highRise ? XMFLOAT4{0.49f, 0.31f, 0.20f, 1} :
                        ((building.id + section + int(floor/3)) % 3 == 0 ? kConcrete : XMFLOAT4{0.27f, 0.39f, 0.46f, 1});
                    wall.Part({3.3f, 0.92f, 0.11f}, {center, floor + 0.53f, -1.02f}, panel, kBalconyRange);
                    wall.Part({3.35f, 0.065f, 0.16f}, {center, floor + 1.015f, -1.02f},
                              kSteel, kBalconyRange);
                    // Застеклённые секции чередуются с открытыми лоджиями.
                    if ((static_cast<int>(floor / 3) + section + (side > 0)) % 4 != 0) {
                        for (float end : {-1.59f, 1.59f})
                            wall.Part({0.04f, 1.9f, 0.96f}, {center + end, floor + 1.92f, -0.48f},
                                      {0.12f, 0.19f, 0.26f, 1}, kBalconyRange);
                        wall.Part({3.26f, 1.84f, 0.04f}, {center, floor + 1.95f, -0.98f},
                                  {0.14f, 0.23f, 0.31f, 1}, kBalconyRange, Surface::kLoggia);
                        for (int j = -2; j <= 2; ++j)
                            wall.Part({0.053f, 1.9f, 0.065f}, {center + j * 0.81f, floor + 1.96f, -1.02f},
                                      kConcrete, kWindowRange);
                        wall.Part({3.32f, 0.08f, 1.12f}, {center, floor + 2.89f, -0.52f},
                                  kConcrete, kBalconyRange);
                    }
                    for (float end : {-1.59f, 1.59f}) {
                        wall.Part({0.10f, 0.92f, 0.97f}, {center + end, floor + 0.53f, -0.48f},
                                  kConcrete, kBalconyRange);
                    }
                }
            }
        }
    }
    return true;
}

void Game::AddStage(const dsim::CityGreenArea& area, const dsim::Mesh* box, float height)
{
    using namespace DirectX;
    if (area.polygon.size() != 4) return;
    const auto a = area.polygon[0], b = area.polygon[1], c = area.polygon[2];
    const float width = std::hypot(b.x - a.x, b.y - a.y);
    const float depth = std::hypot(c.x - b.x, c.y - b.y);
    const Assembly stage {renderObjects_, box,
        XMMatrixRotationY(std::atan2(a.y - b.y, b.x - a.x)) *
        XMMatrixTranslation((a.x + c.x) / 2, height, (a.y + c.y) / 2)};
    for (float x : {-0.45f, 0.45f}) {
        for (float z : {-0.44f, 0.44f}) {
            stage.Part({0.36f, 4, 0.36f}, {x * width, 2, z * depth}, kWood, 3600);
            if (!BlockPassage(stage, simulation_.get(), {x * width, 2, z * depth}, {0.36f, 4, 0.36f}))
                dsim::LogWrite(dsim::LogLevel::Error, "City: cannot create stage post collider");
        }
    }
    stage.Part({width + 1, 0.4f, depth + 1}, {0, 4, 0}, {0.09f, 0.34f, 0.36f, 1}, 3600);
    stage.Part({width, 0.18f, depth}, {0, 4.28f, 0}, kConcrete, 3600);
    stage.Part({0.25f, 3.8f, depth}, {width * 0.48f, 1.9f, 0}, kWood, 3600);
    if (!BlockPassage(stage, simulation_.get(), {width * 0.48f, 1.9f, 0}, {0.25f, 3.8f, depth}))
        dsim::LogWrite(dsim::LogLevel::Error, "City: cannot create stage wall collider");
    if (!BlockPassage(stage, simulation_.get(), {0, 4, 0}, {width + 1, 0.4f, depth + 1}))
        dsim::LogWrite(dsim::LogLevel::Error, "City: cannot create stage roof collider");
}

namespace {
using Point = DirectX::XMFLOAT2;

float DistanceSq(Point a, Point b)
{
    const float x = b.x - a.x, z = b.y - a.y;
    return x * x + z * z;
}

// Проекция на отрезок, ограниченная его концами.
Point Closest(Point p, Point a, Point b)
{
    const float dx = b.x - a.x, dz = b.y - a.y;
    const float lenSq = dx * dx + dz * dz;
    if (lenSq == 0) return a;
    const float t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dz) / lenSq, 0.0f, 1.0f);
    return {a.x + t * dx, a.y + t * dz};
}

// Нечётное число пересечений луча вправо означает попадание внутрь.
// Дополнительно можно оставить зазор до стен под радиус кроны.
bool InPolygon(Point p, const std::vector<Point>& ring, float margin = 0)
{
    bool inside = false;
    for (size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        if (margin > 0 && DistanceSq(p, Closest(p, a, b)) < margin * margin) return true;
        if ((a.y > p.y) != (b.y > p.y) &&
            p.x < a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y)) {
            inside = !inside;
        }
    }
    return inside;
}

bool NearLine(Point p, const std::vector<dsim::CityPolyline>& lines, float radius)
{
    for (const auto& line : lines) {
        const float reach = radius + line.width / 2;
        for (size_t i = 1; i < line.points.size(); ++i) {
            const auto a = line.points[i-1], b = line.points[i];
            if (std::abs(p.x - a.x) > std::abs(b.x - a.x) + reach ||
                std::abs(p.y - a.y) > std::abs(b.y - a.y) + reach) continue;
            if (DistanceSq(p, Closest(p, a, b)) < reach * reach)
                return true;
        }
    }
    return false;
}

// Прямоугольные площадки: полукруг на конце широкой ленты ТЦ захватил
// бы газон через дорогу. Вместо него проверяем две локальные координаты.
bool OnForecourt(Point p, const std::vector<Forecourt>& areas, float margin)
{
    for (const auto& area : areas) {
        const auto a = area.entrance, d = area.direction;
        const float along = (p.x-a.x)*d.x + (p.y-a.y)*d.y;
        if (along < -margin || along > area.depth+margin) continue;
        const float half = area.school && along < 19+margin ? 9.5f : area.width/2;
        if (std::abs((p.x-a.x)*d.y - (p.y-a.y)*d.x) < half+margin) return true;
    }
    return false;
}

// Асфальт, парковочные карманы и плитка. На южной стороне бульвара
// вместо тротуара вдоль бордюра идёт газон (см. surface.hlsli).
bool OnPavement(Point p, const std::vector<Point>& route, const std::vector<std::vector<Point>>& paths)
{
    float station = 0;
    for (size_t i = 1; i < route.size(); ++i) {
        const auto a = route[i - 1], b = route[i];
        const auto q = Closest(p, a, b);
        const float d2 = DistanceSq(p, q);
        if (d2 < 3.9f * 3.9f) return true;
        if (d2 < 7 * 7) {
            const float along = station + std::sqrt(DistanceSq(a, q));
            const bool right = (b.x - a.x) * (p.y - a.y) < (b.y - a.y) * (p.x - a.x);
            if (!right || along <= 436.1f || along >= 762.5f) return true;
            for (const auto& access : kAccesses) {
                if (access.right && along >= access.begin && along <= access.end) return true;
            }
        }
        station += std::sqrt(DistanceSq(a, b));
    }
    for (const auto& path : paths) {
        for (size_t i = 1; i < path.size(); ++i)
            if (DistanceSq(p, Closest(p, path[i - 1], path[i])) < 1.5f * 1.5f) return true;
    }
    return false;
}
} // namespace

void Game::AddApproach(const DirectX::XMMATRIX& entrance, const dsim::Mesh* box)
{
    using namespace DirectX;
    const Point a {XMVectorGetX(entrance.r[3]), XMVectorGetZ(entrance.r[3])};
    const Point d {-XMVectorGetX(entrance.r[2]), -XMVectorGetZ(entrance.r[2])};
    const auto at = [&](float t) { return Point{a.x+t*d.x, a.y+t*d.y}; };
    // Ищем покрытие перед дверью. Если его нет, оставляем входную площадку.
    float depth = 3;
    for (float t = 2; t <= 18; t += 0.5f) {
        const auto p = at(t);
        if (NearLine(p, streets_, 0) || OnPavement(p, route_, mapPaths_)) {
            depth = t+0.5f;
            break;
        }
    }
    const auto world = XMMatrixScaling(2.4f, 0.055f, depth) *
                       XMMatrixTranslation(0, 0.0275f, -depth/2) * entrance;
    renderObjects_.push_back({box, world, {Surface::kPaving, kConcrete}, kFacadeRange});
    approaches_.push_back({{a, at(depth)}, "entrance", 2.4f});
}

void Game::UpdateSound(const dsim::CarPose& pose, bool accelerating, float deltaTime)
{
    if (!engineSound_.Available()) return;
    dsim::SoundFrame frame;
    frame.audible = !settings_.muted && GetForegroundWindow() == MainWindow().Handle();
    if (!frame.audible) {
        engineSound_.Update(frame, deltaTime);
        return;
    }
    const dsim::Camera& listener = cameraMode_ == CameraMode::kOrbit
        ? static_cast<const dsim::Camera&>(orbitCamera_) : freeCamera_;
    const auto eye = listener.GetPosition();
    // Первый столбец матрицы вида — направление вправо в мировых координатах.
    XMFLOAT3 right;
    XMStoreFloat3(&right, XMMatrixTranspose(listener.GetViewMatrix()).r[0]);
    for (const auto& building : mapBuildings_) {
        const auto p = building.bounds.Center;
        frame.city.Add({p.x - eye.x, 3 - eye.y, p.z - eye.z}, right, 135);
    }
    for (size_t i = 0; i < soundTrees_.size(); ++i) {
        const auto p = soundTrees_[i];
        const XMFLOAT3 delta {p.x - eye.x, 5 - eye.y, p.y - eye.z};
        frame.leaves.Add(delta, right, 28);
        if (i % 7 == 0) frame.birds.Add(delta, right, 55);
    }
    frame.daylight = environment_.daylight;
    frame.rain = weather_.Rain();
    frame.wetness = weather_.wetness;
    frame.gust = (0.65f + 0.35f * std::sin(3 * windPhase_)) * (1 + 0.6f * weather_.storm);
    frame.vehicle = Driving() ? 1.f : 0.f;
    frame.rpm = pose.rpm;
    frame.speed = menuOpen_ ? 0.f : pose.speed;
    frame.accelerating = accelerating;
    if (Driving() && std::abs(frame.speed) > 0.01f) {
        for (size_t i = 0; i < pose.wheels.size(); ++i) {
            if (!pose.grounded[i]) continue;
            const auto wheel = pose.wheels[i].r[3];
            const Point p {XMVectorGetX(wheel), XMVectorGetZ(wheel)};
            if (OnPavement(p, route_, mapPaths_) || NearLine(p, streets_, 0) ||
                NearLine(p, approaches_, 0) || OnForecourt(p, forecourts_, 0))
                frame.pavement += 0.25f;
            else frame.ground += 0.25f;
        }
    }
    engineSound_.Update(frame, deltaTime);
}

void Game::UpdateTireMarks(const dsim::CarPose& pose)
{
    using namespace DirectX;
    for (size_t i = 0; i < pose.wheels.size(); ++i) {
        const auto position = pose.wheels[i].r[3];
        const Point p {XMVectorGetX(position), XMVectorGetZ(position)};
        auto& start = markStart_[i];
        if (!pose.skidding[i]) {
            marking_[i] = false;
            continue;
        }
        if (!marking_[i]) {
            start = p;
            marking_[i] = true;
            continue;
        }
        // Накапливаем путь по 30 см: длина полос не зависит от FPS.
        const float length = std::sqrt(DistanceSq(start, p));
        if (length < 0.30f) continue;
        const Point middle {(start.x + p.x) / 2, (start.y + p.y) / 2};
        const float yaw = std::atan2(p.x - start.x, p.y - start.y);
        start = p;
        // До края асфальта 3,9 м, оставляем запас на половину ширины шины.
        float surfaceY = 0;
        for (size_t j = 1; j < route_.size(); ++j) {
            if (DistanceSq(middle, Closest(middle, route_[j - 1], route_[j])) <= 3.78f * 3.78f)
                surfaceY = roadY_;
        }
        if (!surfaceY && NearLine(middle, streets_, -0.12f))
            surfaceY = XMVectorGetY(position) - dsim::DriveSimulation::kWheelRadius > (kStreetY+kDrivewayY)/2
                ? kStreetY : kDrivewayY;
        if (surfaceY > 0) {
            auto& mark = *tireMarks_[nextMark_];
            nextMark_ = (nextMark_ + 1) % tireMarks_.size();
            mark.maxDistance = 60;
            // Перекрытие 2 см скрывает стыки, подъём на 4 мм исключает
            // совпадение глубины с дорогой. Нормаль плоскости остаётся +Y.
            const auto center = XMFLOAT3 {middle.x, surfaceY + 0.004f, middle.y};
            mark.instance.world = XMMatrixScaling(dsim::DriveSimulation::kWheelWidth, 1, length + 0.02f)
                                * XMMatrixRotationY(yaw) * XMMatrixTranslationFromVector(XMLoadFloat3(&center));
            const float radius = length / 2 + 0.12f;
            mark.bounds = mark.lodBounds = BoundingBox(center, {radius, 0.01f, radius});
        }
    }
}

bool Game::AddStreetDetails(const dsim::CityBlock& block, const dsim::Mesh* box,
                            const std::vector<const dsim::Mesh*>& roads)
{
    using namespace DirectX;
    // Направление скамьи в данных отсутствует. Разворачиваем сиденьем
    // к ближайшей точке дорожки; спинка находится сзади, по локальной +Z.
    for (const auto& bench : block.benches) {
        const Point p {bench.x, bench.z};
        float yaw = 0, nearest = 1e9f;
        for (const auto& path : block.paths) {
            for (size_t i = 1; i < path.points.size(); ++i) {
                const Point q = Closest(p, path.points[i - 1], path.points[i]);
                if (DistanceSq(p, q) < nearest) {
                    nearest = DistanceSq(p, q);
                    yaw = std::atan2(p.x - q.x, p.y - q.y);
                }
            }
        }
        const Assembly seat {renderObjects_, box, XMMatrixRotationY(yaw) *
            XMMatrixTranslation(p.x, 0, p.y)};
        seat.Part({1.8f, 0.09f, 0.52f}, {0, 0.5f, 0}, kWood, 250);
        seat.Part({1.8f, 0.32f, 0.07f}, {0, 0.87f, 0.22f}, kWood, 250);
        for (float x : {-0.68f, 0.68f}) {
            seat.Part({0.08f, 0.5f, 0.42f}, {x, 0.25f, 0}, kSteel, 250);
            seat.Part({0.07f, 0.5f, 0.07f}, {x, 0.74f, 0.22f}, kSteel, 250);
        }
        if (!BlockPassage(seat, simulation_.get(), {0, 0.5f, 0}, {1.8f, 1.f, 0.52f}))
            return false;
    }

    // Урны не имеют коллайдера: мелкий декор не должен бить по подвеске.
    for (const auto& item : block.streetFurniture) {
        const Assembly object {renderObjects_, box, XMMatrixTranslation(item.x, 0, item.z)};
        if (item.kind == "waste_basket") {
            object.Part({0.42f, 0.65f, 0.42f}, {0, 0.42f, 0}, kSteel, 110);
            object.Part({0.48f, 0.07f, 0.48f}, {0, 0.76f, 0}, kConcrete, 110);
        } else if (item.kind == "street_lamp") {
            object.Part({0.13f, 3.8f, 0.13f}, {0, 1.9f, 0}, kSteel, 250);
            object.Part({0.38f, 0.22f, 0.38f}, {0, 3.8f, 0}, kEnamel, 250);
            if (simulation_ && !simulation_->AddObstacle({item.x, 1.9f, item.z},
                                                          {0.13f, 3.8f, 0.13f}, 0)) return false;
        }
    }

    // Фиксированный seed: при перезапуске рощи остаются на тех же местах.
    std::mt19937 random(27848989u); // OSM ID бульвара
    std::uniform_real_distribution<float> unit(0, 1);
    std::vector<Point> trees;
    size_t planted = 0;
    // Учитываем скосы карманов и запас под крону за их внешним краем.
    const auto nearAccess = [](Point p, float margin) {
        const float dx = p.x + 151.99f, dz = p.y - 26.14f;
        const float station = kBankStation + dx * 0.99f - dz * 0.141f;
        const float left = dx * 0.141f + dz * 0.99f;
        for (const auto& access : kAccesses) {
            if (access.right != (left < 0)) continue;
            const float pad = dsim::RoadAccess::kRamp + margin;
            if (station >= access.begin - pad && station <= access.end + pad &&
                std::abs(left) < (access.parking ? 11.5f : 8.f) + margin) return true;
        }
        return false;
    };
    struct TreeMeshes { const dsim::Mesh *trunk, *canopy, *farTrunk, *farCanopy; };
    std::array<TreeMeshes, 2*kTreeVariants> models {};
    const auto folder = ExeDirectory() + L"assets\\city\\vegetation\\";
    for (uint32_t i = 0; i < models.size(); ++i) {
        auto& tree = models[i];
        const auto prefix = folder + (i < kTreeVariants ? L"poplar-" : L"birch-") +
                            std::to_wstring(i % kTreeVariants);
        tree.trunk = AddMesh(dsim::MeshIO::Load(prefix + L"-lod1-wood.dsmesh"));
        tree.canopy = AddMesh(dsim::MeshIO::Load(prefix + L"-lod1-leaves.dsmesh"));
        tree.farTrunk = AddMesh(dsim::MeshIO::Load(prefix + L"-lod2-wood.dsmesh"));
        tree.farCanopy = AddMesh(dsim::MeshIO::Load(prefix + L"-lod2-leaves.dsmesh"));
        if (!tree.trunk || !tree.canopy || !tree.farTrunk || !tree.farCanopy) return false;
    }
    const auto loadTree = [&](const wchar_t* name, TreeTextures& maps) {
        return maps.wood.LoadFromFile(device_.D3DDevice(), device_.Context(), folder + name + L"-wood.png",
                                   dsim::gfx::TextureColorSpace::kSrgb) &&
            maps.leaves.LoadFromFile(device_.D3DDevice(), device_.Context(), folder + L"sprig.png",
                                     dsim::gfx::TextureColorSpace::kLinear);
    };
    if (!loadTree(L"lombardy-poplar", poplarMaps_) ||
        !loadTree(L"silver-birch", birchMaps_)) return false;
    const auto leafy = [&](XMFLOAT4 color) {
        dsim::Material material(Surface::kSprig, color);
        material.albedoTexture = &sprig_;
        return material;
    };
    size_t poplars = 0;
    size_t birches = 0;
    struct TreePlacement { size_t tree, first, end; };
    std::vector<TreePlacement> roadsideTrees;
    struct Trunk { size_t tree; float radius; Point offset; };
    std::vector<Trunk> trunks;
    const auto freeForTree = [&](Point p, size_t ignore) {
        if (!boundary_.empty() && !InPolygon(p, boundary_)) return false;
        // Открытые углы у регулируемых перекрёстков и переходов.
        for (const auto& signal : block.signals)
            if (DistanceSq(p, signal.point) < 19*19) return false;
        // Проезжая часть с тротуарами занимает по 7 м с каждой стороны.
        if (NearLine(p, block.boulevards, 8.5f) || NearLine(p, block.paths, 2.2f) ||
            NearLine(p, streets_, 2.2f) || NearLine(p, approaches_, 1.2f)) return false;
        for (const auto& building : block.buildings) {
            if (InPolygon(p, building.footprint, 4)) return false;
        }
        for (const auto& bench : block.benches) {
            if (DistanceSq(p, {bench.x, bench.z}) < 4) return false;
        }
        for (size_t i = 0; i < trees.size(); ++i) {
            if (i != ignore && DistanceSq(p, trees[i]) < 25) return false; // хотя бы 5 м между стволами
        }
        // Открытые места перед сценой и входом «Восхода».
        if (p.x > 78 && p.x < 103 && p.y > 37 && p.y < 55) return false;
        if (p.x > 417 && p.x < 465 && p.y > -431 && p.y < -400) return false;
        return true;
    };
    const auto plant = [&](Point p, bool roadside = false) {
        if (!freeForTree(p, trees.size())) return;
        trees.push_back(p);
        const float size = 0.75f + 0.55f * unit(random);
        const float tone = unit(random);
        const auto placement = XMMatrixScaling(size, size, size) *
            XMMatrixRotationY(unit(random) * XM_2PI) * XMMatrixTranslation(p.x, 0, p.y);
        // Резервируем место и расходуем те же случайные числа, чтобы локальная
        // вырубка у въездов не переставляла деревья в остальных дворах.
        if (nearAccess(p, 2) || OnForecourt(p, forecourts_, 1.6f)) return;
        ++planted;
        if (roadside) ++poplars;
        else ++birches;
        const uint32_t frame = (roadside ? 0 : kTreeVariants) +
            static_cast<uint32_t>(tone * kTreeVariants) % kTreeVariants;
        const auto& tree = models[frame];
        const float width = 1.f + 0.19f * std::sin(p.x * 1.73f);
        const float depth = 1.f + 0.16f * std::cos(p.y * 2.51f);
        auto shape = XMMatrixScaling(width, 1, depth);
        shape.r[1] = XMVectorSet(0.06f * std::sin(p.y), 1, 0, 0);
        // Подгоняем высоту моделей 25 и 18 м к масштабу аллеи.
        const auto world = shape * XMMatrixScaling(0.8f, 0.72f, 0.8f) * placement;
        const auto& maps = roadside ? poplarMaps_ : birchMaps_;
        const float light = 0.85f + 0.3f * tone;
        dsim::Material green(Surface::kSprig, {(roadside ? .12f : .19f)*light,
            (roadside ? .32f : .39f)*light, .055f*light, 1});
        green.albedoTexture = &maps.leaves;
        dsim::Material bark(roadside ? Surface::kBark : Surface::kBirch, {1, 1, 1, 1});
        bark.albedoTexture = &maps.wood;
        // Сечение ствола на уровне бампера совпадает с основанием в generate_trees.py.
        const auto axis = XMVector3TransformNormal(roadside ? XMVectorSet(0, 0.8f, -0.02f, 0)
            : XMVectorSet(0.05f, 0.8f, 0.06f, 0), world);
        const float radius = (roadside ? 0.45f : 0.17f) * size * 0.8f * std::sqrt(width * depth);
        trunks.push_back({trees.size()-1, radius, {XMVectorGetX(axis), XMVectorGetZ(axis)}});
        const size_t first = renderObjects_.size();
        renderObjects_.push_back({tree.trunk, world, bark, 2000});
        renderObjects_.push_back({tree.canopy, world, green, 2000});
        renderObjects_.push_back({tree.farTrunk, world, bark, 2000});
        renderObjects_.push_back({tree.farCanopy, world, green, 2000});
        renderObjects_[first].shadowLod = tree.farTrunk;
        renderObjects_[first+1].shadowLod = tree.farCanopy;
        for (size_t i = first; i < first+4; ++i) {
            renderObjects_[i].treeFrame = frame;
            renderObjects_[i].treeLevel = i < first+2 ? RenderObject::TreeLevel::kNear : RenderObject::TreeLevel::kFar;
        }
        if (roadside) roadsideTrees.push_back({trees.size() - 1, first, renderObjects_.size()});
    };

    // Шаг отсчитываем по всей ломаной, сохраняя остаток при переходе
    // к следующему отрезку. Через 11 м — деревья, через 33 м — пара фонарей.
    for (const auto& road : block.boulevards) {
        float offset = 8;
        int sample = 0;
        for (size_t i = 1; i < road.points.size(); ++i) {
            const auto a = road.points[i - 1], b = road.points[i];
            const float length = std::sqrt(DistanceSq(a, b));
            if (length == 0) continue;
            const float dx = (b.x - a.x) / length, dz = (b.y - a.y) / length;
            for (; offset < length; offset += 11, ++sample) {
                const Point center {a.x + dx * offset, a.y + dz * offset};
                for (float side : {-1.0f, 1.0f}) {
                    plant({center.x - side * dz * 10, center.y + side * dx * 10}, true);
                    if (sample % 3 != 0) continue;
                    // Стойка на краю тротуара, консоль над асфальтом.
                    const Point p {center.x - side * dz * 4.5f, center.y + side * dx * 4.5f};
                    if (nearAccess(p, 0.5f) || NearLine(p, block.boulevards, 4) ||
                        NearLine(p, streets_, 0.65f)) continue;
                    const float yaw = std::atan2(side * dz, -side * dx);
                    // Заглубляем стойку до грунта, в том числе на поперечном уклоне.
                    const auto placement = XMMatrixRotationY(yaw) * XMMatrixTranslation(p.x, 0, p.y);
                    AddStreetLamp(box, placement);
                }
            }
            offset -= length;
        }
    }

    // Ряды за кромкой городских улиц и отдельные деревья вдоль проездов.
    for (const auto& road : streets_) {
        const float spacing = road.lanes ? 11.f : 26.f;
        float offset = spacing * unit(random);
        for (size_t i = 1; i < road.points.size(); ++i) {
            const auto a = road.points[i-1], b = road.points[i];
            const float length = std::sqrt(DistanceSq(a, b));
            if (length == 0) continue;
            const float dx = (b.x-a.x)/length, dz = (b.y-a.y)/length;
            for (; offset < length; offset += spacing) {
                for (float side : {-1.f, 1.f}) {
                    if (unit(random) < (road.lanes ? 0.12f : 0.43f)) continue;
                    const float distance = side * (road.width/2 + 4.5f + unit(random)*2);
                    plant({a.x + dx*offset - dz*distance, a.y + dz*offset + dx*distance},
                          road.lanes && unit(random) < 0.78f);
                }
            }
            offset -= length;
        }
    }

    // В парках плотная посадка, во дворах — редкие группы. Кандидаты
    // распределены по сетке со случайным сдвигом внутри ячейки.
    for (float x = block.bounds.x; x < block.bounds.z; x += 13) {
        for (float z = block.bounds.y; z < block.bounds.w; z += 13) {
            const Point p {x + unit(random) * 11, z + unit(random) * 11};
            const bool park = std::any_of(block.greenAreas.begin(), block.greenAreas.end(),
                [&](const auto& area) { return area.kind == "park" && InPolygon(p, area.polygon); });
            if (park || unit(random) < 0.18f) plant(p);
        }
    }
    // Сдвигаем только уже расставленные тополя: генерация дворов и фонарей
    // не зависит от того, удалось ли найти место для нового положения ствола.
    for (const auto& entry : roadsideTrees) {
        auto& p = trees[entry.tree];
        const Point shifted {p.x + 1.85f * std::sin(2.31f*p.x + p.y),
                             p.y + 0.92f * std::cos(p.x + 1.73f*p.y)};
        if (nearAccess(shifted, 2) || OnForecourt(shifted, forecourts_, 1.6f) || !freeForTree(shifted, entry.tree) ||
            DistanceSq(shifted, Closest(shifted, kTrailStart, kTrailEnd)) < 2.25f) continue;
        const auto move = XMMatrixTranslation(shifted.x - p.x, 0, shifted.y - p.y);
        for (size_t i = entry.first; i < entry.end; ++i)
            renderObjects_[i].world = renderObjects_[i].world * move;
        p = shifted;
    }
    // Высокие тополя обрамляют подход к воротам. Не сдвигаем их вместе
    // с остальной аллеей и сохраняем коллизии и шум листвы общим путём.
    for (const auto& area : forecourts_) {
        if (!area.school) continue;
        for (float side : {-1.f, 1.f}) {
            plant(area.At(side*8, 45), true);
            plant(area.At(side*9.5f, 32), true);
            plant(area.At(side*13, 16));
            plant(area.At(side*21, 33), true);
            plant(area.At(side*27, 16));
            plant(area.At(side*28, 33), true);
        }
    }
    // Только реальные посадки после всех сдвигов, без резервов у въездов.
    if (simulation_) {
        soundTrees_.reserve(trunks.size());
        for (const auto& trunk : trunks) {
            const auto p = trees[trunk.tree];
            soundTrees_.push_back(p);
            if (!simulation_->AddTree({p.x + trunk.offset.x, p.y + trunk.offset.y}, trunk.radius)) return false;
        }
    }
    auto grass = std::make_unique<dsim::Mesh>();
    auto blades = std::make_unique<dsim::Mesh>();
    auto bush = std::make_unique<dsim::Mesh>();
    BuildGrass(*grass, *blades);
    BuildShrub(*bush);
    const auto* patch = AddMesh(std::move(grass));
    const auto* fine = AddMesh(std::move(blades));
    const auto* shrub = AddMesh(std::move(bush));
    if (!patch || !fine || !shrub) return false;
    std::mt19937 lawn(1605);
    // Газон вдоль южной аллеи. У трёхметровых дорожек оставляем запас
    // под радиус куста или пучка травы. Разрывы сохраняют подходы к зебре.
    size_t patches = 0, shrubs = 0;
    const auto addGrass = [&](const XMMATRIX& world, float dry) {
        const dsim::Material grassColor(Surface::kBlade,
            {0.095f + 0.14f*dry, 0.24f + 0.07f*dry, 0.045f, 1});
        renderObjects_.push_back({patch, world, grassColor, 48});
        renderObjects_.push_back({fine, world, grassColor, kFineGrassRange});
        ++patches;
    };
    for (float x = -132; x < 135; x += 0.88f) {
        const float alley = -15.16f - 0.147f * (x - 24.48f);
        for (int row = 0; row < 7; ++row) {
            const bool hedge = row == 0 && (x < -82 || (x > -45 && x < 44) || x > 98);
            const bool cluster = row == 1 && std::sin(x * 0.46f) > 0.81f;
            const bool woody = hedge || cluster;
            if (!woody && unit(lawn) < 0.34f) continue;
            Point p {x + unit(lawn) * 0.42f, alley + 2.7f + row * 0.89f + unit(lawn) * 0.4f};
            if (OnForecourt(p, forecourts_, 0.9f) || NearLine(p, streets_, 1) ||
                NearLine(p, block.paths, 2.48f) || NearLine(p, block.boulevards, 8.3f) ||
                DistanceSq(p, Closest(p, kTrailStart, kTrailEnd)) < 1.44f) continue;
            if (woody && std::any_of(trees.begin(), trees.end(),
                    [&](Point tree) { return DistanceSq(tree, p) < 1.7f; })) continue;
            const float size = 0.72f + 0.36f * unit(lawn);
            const auto world = XMMatrixScaling(size, size, size) * XMMatrixRotationY(unit(lawn) * XM_2PI)
                             * XMMatrixTranslation(p.x, 0, p.y);
            if (woody) {
                renderObjects_.push_back({shrub, world, leafy({0.12f, 0.28f + unit(lawn)*0.12f, 0.038f, 1}), 175});
                ++shrubs;
            } else {
                addGrass(world, unit(lawn));
            }
        }
    }
    // По другую сторону аллеи и в промежутках между тополями — нерегулярные
    // группы. Оставляем свободными дорожки, срезанный угол и подходы к зданиям.
    for (float x = -132; x < 135; x += 0.84f) {
        const float alley = -15.16f - 0.147f * (x - 24.48f);
        for (float z : {-5.2f, -4.25f, -3.4f, -2.55f, 9.1f, 10.f}) {
            const float density = 0.65f + 0.24f * std::sin(x * 0.53f + z * 0.7f);
            if (unit(lawn) > density) continue;
            const Point p {x + unit(lawn)*0.6f, alley + z + (unit(lawn)-0.5f)*0.42f};
            if (OnForecourt(p, forecourts_, 0.6f) || NearLine(p, streets_, 1) ||
                NearLine(p, block.paths, 2.4f) || NearLine(p, block.boulevards, 7.9f) ||
                nearAccess(p, 1) || DistanceSq(p, Closest(p, kTrailStart, kTrailEnd)) < 1.44f) continue;
            if (std::any_of(block.buildings.begin(), block.buildings.end(),
                    [&](const auto& building) { return InPolygon(p, building.footprint, 1.5f); })) continue;
            const float scale = 0.76f + 0.3f * unit(lawn);
            const auto world = XMMatrixScaling(scale, scale, scale) * XMMatrixRotationY(unit(lawn)*XM_2PI)
                             * XMMatrixTranslation(p.x, 0, p.y);
            addGrass(world, unit(lawn));
        }
    }

    // Правая обочина: в CreateBoulevard каждый четырёхугольник хранит
    // по две вершины в начале и конце. UV задают расстояние вдоль и поперёк.
    // Берём только обычную полосу 4,1–6,5 м, без въездов и скосов.
    for (const auto* road : roads) {
        const auto& vertices = road->GetVertices();
        for (size_t i = 0; i + 3 < vertices.size(); i += 4) {
            const auto* v = &vertices[i];
            const float begin = v[0].uv.x * 8, end = v[2].uv.x * 8;
            if (end < kBankStation + 18 || begin > kBankStation + 335) continue;
            const auto offset = [&](int j) { return (v[j].uv.y - 0.5f) * 14; };
            if (std::abs(offset(0)-4.1f) > 0.01f || std::abs(offset(1)-6.5f) > 0.01f ||
                std::abs(offset(3)-6.5f) > 0.01f) continue;
            const auto normal = XMLoadFloat3(&v[0].normal);
            const auto tilt = XMMatrixRotationAxis(XMVector3Cross(g_XMIdentityR1, normal),
                                                    std::acos(std::clamp(v[0].normal.y, -1.f, 1.f)));
            for (float station = begin + 0.85f; station < end - 0.8f; station += 0.94f) {
                if (station < kBankStation + 18 || station > kBankStation + 335) continue;
                if (std::any_of(std::begin(kAccesses), std::end(kAccesses), [&](const auto& access) {
                    return access.right && station > access.begin - dsim::RoadAccess::kRamp - 1 &&
                           station < access.end + dsim::RoadAccess::kRamp + 1;
                })) continue;
                const float t = (station - begin) / (end - begin);
                const auto inner = XMVectorLerp(XMLoadFloat3(&v[0].position), XMLoadFloat3(&v[2].position), t);
                const auto outer = XMVectorLerp(XMLoadFloat3(&v[1].position), XMLoadFloat3(&v[3].position), t);
                for (float side : {0.31f, 0.69f}) {
                    if (unit(lawn) < 0.24f) continue;
                    const auto center = XMVectorLerp(inner, outer, side + (unit(lawn)-0.5f)*0.08f);
                    const Point p {XMVectorGetX(center), XMVectorGetZ(center)};
                    if (OnForecourt(p, forecourts_, 0.7f) || NearLine(p, block.paths, 2.3f) ||
                        NearLine(p, streets_, 0.7f)) continue;
                    const auto world = XMMatrixScaling(0.82f, 0.62f, 0.82f) * XMMatrixRotationY(unit(lawn)*XM_2PI)
                                     * tilt * XMMatrixTranslationFromVector(center);
                    addGrass(world, unit(lawn));
                }
            }
        }
    }
    // Палисадники по обе стороны от подъезда. Отступ по нормали к стене
    // оставляет место для ступеней и выступающих лоджий.
    for (const auto& path : approaches_) {
        const auto a = path.points.front(), b = path.points.back();
        const float length = std::sqrt(DistanceSq(a, b));
        const float dx = (b.x-a.x)/length, dz = (b.y-a.y)/length;
        for (float side : {-1.f, 1.f}) {
            const int count = 2 + int(5*unit(lawn));
            for (int j = 0; j < count; ++j) {
                const float offset = side*(2.45f+j*1.04f);
                const float depth = 2.7f + unit(lawn)*0.46f;
                const Point p {a.x+dx*depth+dz*offset, a.y+dz*depth-dx*offset};
                if (NearLine(p, streets_, 1) || NearLine(p, block.paths, 2.5f) ||
                    NearLine(p, approaches_, 1) || NearLine(p, block.boulevards, 8) ||
                    std::any_of(block.buildings.begin(), block.buildings.end(),
                        [&](const auto& home) { return InPolygon(p, home.footprint, 1.1f); })) continue;
                const float size = 0.75f + unit(lawn)*0.4f;
                const auto world = XMMatrixScaling(size, size, size)*XMMatrixRotationY(unit(lawn)*XM_2PI) *
                                   XMMatrixTranslation(p.x, 0, p.y);
                renderObjects_.push_back({shrub, world, leafy({0.09f, 0.21f+unit(lawn)*0.1f, 0.045f, 1}), 125});
                ++shrubs;
            }
        }
    }
    // Подлесок у стволов. Проверяем всю группу с запасом на радиус пучков,
    // чтобы не запускать обход дорожной сети для каждой травинки.
    for (const auto& trunk : trunks) {
        const auto root = trees[trunk.tree];
        const float angle = unit(lawn)*XM_2PI;
        const Point p {root.x+1.9f*std::cos(angle), root.y+1.9f*std::sin(angle)};
        if (OnForecourt(p, forecourts_, 2.3f) || NearLine(p, streets_, 2.1f) ||
            NearLine(p, approaches_, 2.1f) || NearLine(p, block.paths, 3.6f) ||
            NearLine(p, block.boulevards, 9.1f) || nearAccess(p, 2) ||
            DistanceSq(p, Closest(p, kTrailStart, kTrailEnd)) < 9) continue;
        const bool hedge = unit(lawn) < 0.55f;
        for (int j = 0; j < 8; ++j) {
            const float a = angle + j*2.4f;
            const float r = 1.15f * std::sqrt(unit(lawn));
            const float size = 0.65f + 0.55f * unit(lawn);
            const auto world = XMMatrixScaling(size, size, size) * XMMatrixRotationY(a) *
                XMMatrixTranslation(p.x+r*std::cos(a), 0, p.y+r*std::sin(a));
            if (hedge && j < 2) {
                renderObjects_.push_back({shrub, world, leafy({0.08f, 0.19f+unit(lawn)*0.14f, 0.04f, 1}), 140});
                ++shrubs;
            } else addGrass(world, unit(lawn));
        }
    }
    // Невысокие изгороди перед оградой и по сторонам школьного двора.
    for (const auto& area : forecourts_) {
        if (!area.school) continue;
        const auto hedge = [&](float x, float d) {
            const auto p = area.At(x, d);
            if (NearLine(p, block.paths, 2.4f) || NearLine(p, streets_, 1.3f)) return;
            const auto world = XMMatrixScaling(1.05f, 0.68f+0.12f*unit(lawn), 1.05f) *
                XMMatrixRotationY(unit(lawn)*XM_2PI) * XMMatrixTranslation(p.x, 0, p.y);
            renderObjects_.push_back({shrub, world, leafy({0.18f, 0.19f+0.14f*unit(lawn), 0.037f, 1}), 135});
            ++shrubs;
        };
        for (float side : {-1.f, 1.f}) {
            for (float x = 6; x < (side > 0 ? 41 : 29); x += 0.87f) {
                hedge(side*x, 28.5f);
                hedge(side*x, 36);
            }
            for (float d = 3; d < 26; d += 0.84f) hedge(side*10.6f, d);
        }
    }
    dsim::LogWrite(dsim::LogLevel::Info, std::format(
        "Street: {} trees ({} poplars, {} birches), {} lamps, {} shrubs, {} grass patches",
        planted, poplars, birches, lamps_.size(), shrubs, patches));
    return true;
}

void Game::AddStreetLamp(const dsim::Mesh* box, const DirectX::XMMATRIX& placement)
{
    using namespace DirectX;
    const Assembly lamp {renderObjects_, box, placement};
    lamp.Part({0.19f, 7.5f, 0.19f}, {0, 3.75f, 0}, kSteel, 650);
    lamp.Part({0.15f, 0.15f, 2}, {0, 7.45f, 0.95f}, kSteel, 650);
    lamp.Part({0.52f, 0.18f, 1.06f}, {0, 7.33f, 2}, kSteel, 650);
    lamp.Part({0.46f, 0.13f, 0.96f}, {0, 7.18f, 2}, {1, .54f, .26f, 1}, 650, Surface::kLamp);
    StreetLamp light;
    XMStoreFloat3(&light.position, XMVector3TransformCoord(XMVectorSet(0, 7.18f, 2, 1), placement));
    // Наклон на 14° по направлению консоли к середине дороги.
    XMStoreFloat4(&light.axis, XMVector3TransformNormal(XMVectorSet(0, -.970f, .242f, 0), placement));
    lamps_.push_back(light);
}

bool Game::AddCrossing(const dsim::Mesh* box, float roadY)
{
    using namespace DirectX;
    // У перехода почти прямая ось. Привязываем локальные смещения к отрезку
    // маршрута, на котором находится центр зебры. +X вправо, +Z вдоль дороги.
    float remaining = kCrossing;
    for (size_t i = 1; i < route_.size(); ++i) {
        const auto a = route_[i - 1], b = route_[i];
        const float length = std::sqrt(DistanceSq(a, b));
        if (remaining > length) {
            remaining -= length;
            continue;
        }
        const float yaw = std::atan2(b.x - a.x, b.y - a.y);
        const float t = remaining / length;
        const auto world = XMMatrixRotationY(yaw) * XMMatrixTranslation(
            std::lerp(a.x, b.x, t), roadY, std::lerp(a.y, b.y, t));
        const Assembly crossing {renderObjects_, box, world};
        const auto obstacle = [&](XMFLOAT3 center, XMFLOAT3 size) {
            if (!simulation_) return true;
            XMFLOAT3 position;
            XMStoreFloat3(&position, XMVector3TransformCoord(XMLoadFloat3(&center), world));
            return simulation_->AddObstacle(position, size, yaw);
        };
        // Проём оставляем шире разметки на длину скосов бордюра.
        constexpr float kGap = 2 + dsim::RoadAccess::kRamp;
        constexpr XMFLOAT4 kYellow {0.98f, 0.62f, 0.025f, 1};
        constexpr XMFLOAT4 kGalvanized {0.43f, 0.46f, 0.48f, 1};
        const auto railing = [&](float x, float from, float to) {
            // Секции длиной 3 м, две перекладины и общие стойки.
            constexpr float kPitch = 3;
            constexpr float kRange = 190;
            for (float z = from; z <= to; z += kPitch)
                crossing.Part({0.055f, 0.86f, 0.055f}, {x, 0.43f, z}, kYellow, kRange);
            for (float h : {0.49f, 0.84f})
                crossing.Part({0.05f, 0.05f, to - from}, {x, h, (from + to) / 2}, kYellow, kRange);
            // Упрощённый сплошной барьер для кузова, без контакта с подвеской.
            return obstacle({x, 0.43f, (from + to) / 2}, {0.06f, 0.86f, to - from});
        };
        for (const float side : {-1.f, 1.f}) {
            if (!railing(side * 4.29f, -kGap - 51, -kGap) ||
                !railing(side * 4.29f, kGap, kGap + 24)) return false;
            const float x = side * 4.86f, z = -side * 2.65f;
            // Ставим по ходу движения перед зеброй, за ограждением вне пандуса.
            const float poleZ = -side * (kGap + .25f);
            AddStreetLamp(box, XMMatrixRotationY(-side*XM_PIDIV2) *
                          XMMatrixTranslation(x,0,poleZ) * world);
            if (!obstacle({x,3.75f,poleZ}, {.19f,7.5f,.19f})) return false;
            crossing.Part({0.075f, 2.6f, 0.075f}, {x, 1.3f, z}, kGalvanized, 210);
            for (float h : {0.25f, 0.65f, 1.05f})
                crossing.Part({0.08f, 0.2f, 0.08f}, {x, h, z}, kSteel, 65);
            crossing.Part({0.91f, 0.91f, 0.045f}, {x, 2.75f, z}, kGalvanized, 210,
                          Surface::kCrossingSign);
            if (!obstacle({x, 1.3f, z}, {0.075f, 2.6f, 0.075f})) return false;
        }
        break;
    }
    return true;
}

void Game::UpdateStreetLights(const FrameConstants& frame)
{
    StreetLights lights {};
    lights.facades = facades_;
    if (frame.lampPower > 0) {
        constexpr float kRange = 48, kFadeRange = 16, kMargin = 12;
        // Девятый кандидат задаёт непрерывный порог исключения из восьмёрки.
        constexpr size_t kCount = std::tuple_size_v<decltype(lights.lamps)>;
        std::array<float, kCount + 1> scores;
        scores.fill(kRange + kMargin);
        const auto eye = XMLoadFloat3(&frame.cameraPosition);
        for (const auto& [lamp, axis] : lamps_) {
            const auto point = XMLoadFloat3(&lamp);
            const float d2 = XMVectorGetX(XMVector3LengthSq(point - eye));
            if (d2 >= kRange * kRange) continue;
            XMFLOAT4 clip;
            XMStoreFloat4(&clip, XMVector3Transform(point, frame.viewProj));
            const float outside = (std::max)(std::abs(clip.x), std::abs(clip.y)) - clip.w;
            const float distance = std::sqrt(d2);
            const float score = distance + (frame.probeCapture ? 0.f : std::clamp(outside, 0.f, kMargin));
            if (score >= scores.back()) continue;
            size_t i = kCount;
            while (i > 0 && scores[i - 1] > score) {
                scores[i] = scores[i - 1];
                if (i < kCount) {
                    lights.lamps[i] = lights.lamps[i - 1];
                    lights.lampAxes[i] = lights.lampAxes[i - 1];
                }
                --i;
            }
            scores[i] = score;
            const float fade = std::clamp((kRange - distance) / kFadeRange, 0.f, 1.f);
            if (i < kCount) {
                lights.lamps[i] = {lamp.x, lamp.y, lamp.z, fade * frame.lampPower};
                lights.lampAxes[i].direction = {axis.x, axis.y, axis.z};
            }
        }
        constexpr float kSwapRange = 5;
        for (size_t i = 0; i < kCount; ++i)
            lights.lamps[i].w *= std::clamp((scores.back() - scores[i]) / kSwapRange, 0.f, 1.f);
    }
    if (simulation_) {
        using Car = dsim::DriveSimulation;
        const auto body = simulation_->GetPose().body;
        // По высоте и ширине — центры диодов. Начало пучка немного
        // вынесено вперёд за стекло, чтобы не освещать свой бампер.
        XMStoreFloat4(&lights.headlightCenter, body.r[3] + body.r[2] * 2.09f +
                      body.r[1] * (0.80f - dsim::DriveSimulation::kRideHeight));
        lights.headlightCenter.w = frame.lampPower;
        XMStoreFloat4(&lights.forward, body.r[2]);
        XMStoreFloat4(&lights.right, body.r[0]);
        XMStoreFloat4(&lights.underbody, body.r[3] + body.r[1] * (Car::kClearance - Car::kRideHeight));
        lights.underbody.w = Car::kClearance;
        lights.footprint = {Car::kWidth / 2, (Car::kFront + Car::kRear) / 2,
                            Car::kTrack / 2, Car::kWheelBase / 2};
    }
    // Захват витрин не должен менять пару фонарей основной камеры.
    if (!frame.probeCapture) {
        const auto previous = spotPass_.positions;
        const UINT oldCount = spotPass_.count;
        spotPass_.count = 0;
        if (spotShadows_ && shadowsEnabled_ && frame.lampPower > 0 && !debugShadow_ && !debugNormals_) {
            const auto eye = XMLoadFloat3(&frame.cameraPosition);
            const auto car = simulation_ ? simulation_->GetPose().body.r[3] : eye;
            constexpr float kHysteresis = 2.f;
            for (UINT slice = 0; slice < dsim::SpotShadowPass::kCount; ++slice) {
                size_t best = lights.lamps.size();
                float bestScore = 1000.f;
                for (size_t i = 0; i < lights.lamps.size(); ++i) {
                    if (lights.lamps[i].w <= 0 || lights.lampAxes[i].shadowSlice >= 0) continue;
                    const auto point = XMLoadFloat4(&lights.lamps[i]);
                    float score = (std::min)(XMVectorGetX(XMVector3Length(point - eye)),
                                             XMVectorGetX(XMVector3Length(point - car)));
                    for (UINT j = 0; j < oldCount; ++j)
                        if (XMVector3Equal(point, XMLoadFloat3(&previous[j]))) score -= kHysteresis;
                    if (score < bestScore) {
                        bestScore = score;
                        best = i;
                    }
                }
                if (best == lights.lamps.size()) break;
                lights.lampAxes[best].shadowSlice = static_cast<int>(slice);
                spotPass_.SetLight(slice, lights.lamps[best], lights.lampAxes[best].direction);
                lights.spotLightViewProj[slice] = spotPass_.matrices[slice];
                ++spotPass_.count;
            }
        }
    }
    streetLightBuffer_.Update(&lights, sizeof(lights));
}

} // namespace game
