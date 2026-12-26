#include "Game.h"

#include <Engine/Assets/MeshFactory.h>
#include <Engine/Core/Log.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <random>

namespace game {
namespace {
using namespace DirectX;
using dsim::Surface;

// Размеры и отступы ниже — художественные допущения в метрах.
// Дальний LOD — сама оболочка с процедурными окнами. Два ближних
// добавляют группы деталей, переключаемые целиком для каждого дома.
constexpr float kFacadeRange = 320.0f;
constexpr float kBalconyRange = 135.0f;
constexpr XMFLOAT4 kSteel {0.085f, 0.105f, 0.125f, 1};
constexpr XMFLOAT4 kConcrete {0.66f, 0.64f, 0.56f, 1};
constexpr XMFLOAT4 kWood {0.48f, 0.21f, 0.075f, 1};

// Локальная система фасада, скамьи или фонаря. Сначала задаём габариты
// детали и сдвиг внутри модели, потом поворачиваем и переносим модель целиком.
struct Assembly
{
    std::vector<RenderObject>& objects;
    const dsim::Mesh* box;
    XMMATRIX placement;
    BoundingBox bounds {};

    void Part(XMFLOAT3 size, XMFLOAT3 center, XMFLOAT4 color, float range,
              Surface surface = Surface::kSolid) const
    {
        const auto world = XMMatrixScaling(size.x, size.y, size.z) *
            XMMatrixTranslation(center.x, center.y, center.z) * placement;
        objects.push_back({box, world, {surface, color}, range, bounds});
    }
};

// Собственное начертание названия «ВОСХОД» на сетке 5×7. Каждый непрерывный
// ряд закрашенных клеток становится одной планкой световой вывески.
void AddSign(const Assembly& wall, float height)
{
    constexpr unsigned kLetters[][7] = {
        {30,17,17,30,17,17,30}, {14,17,17,17,17,17,14}, {15,16,16,16,16,16,15},
        {17,17,10,4,10,17,17}, {14,17,17,17,17,17,14}, {6,10,10,10,10,31,17}
    };
    constexpr float kStep = 0.37f;
    wall.Part({14, 3.2f, 0.4f}, {0, height + 1.5f, -0.15f}, kSteel, kFacadeRange);
    for (int letter = 0; letter < 6; ++letter) {
        for (int row = 0; row < 7; ++row) {
            const auto ink = [&](int x) { return (kLetters[letter][row] & (16u >> x)) != 0; };
            for (int x = 0; x < 5;) {
                if (!ink(x)) {
                    ++x;
                    continue;
                }
                const int start = x;
                while (x < 5 && ink(x)) ++x;
                const float offset = (6 * letter + (start + x) * 0.5f - 17.5f) * kStep;
                wall.Part({(x - start) * kStep, kStep, 0.12f},
                    {offset, height + 1.5f + (3 - row) * kStep, -0.4f},
                    {1, 0.42f, 0.10f, 1}, kFacadeRange, Surface::kLamp);
            }
        }
    }
}
} // namespace

void Game::AddBuildingDetails(const dsim::CityBuilding& building, float height, const dsim::Mesh* box)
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
    for (size_t i = 0; i < ring.size(); ++i) {
        auto a = ring[i], b = ring[(i + 1) % ring.size()];
        if (area < 0) std::swap(a, b); // наружу всегда смотрит локальная ось -Z
        const float length = std::hypot(b.x - a.x, b.y - a.y);
        if (length < 0.4f) continue;
        const float yaw = std::atan2(a.y - b.y, b.x - a.x);
        const Assembly wall { renderObjects_, box, XMMatrixRotationY(yaw) *
            XMMatrixTranslation((a.x + b.x) / 2, 0, (a.y + b.y) / 2), bounds };
        wall.Part({length, 0.38f, 0.26f}, {0, height + 0.15f, 0}, kConcrete, kFacadeRange);
        if (i == mainWall && building.name == "Восход") AddSign(wall, height);
        if (length < 8) continue;
        const bool residential = building.kind == "apartments";
        if (!residential && i != mainWall) continue;
        // Секция жилого дома — подъезд и две вертикальные группы балконов.
        const int sections = residential ? (std::max)(1, static_cast<int>(length / 21)) : 1;
        const float span = length / static_cast<float>(sections);
        for (int section = 0; section < sections; ++section) {
            const float x = (section + 0.5f) * span - length / 2;
            wall.Part({2.1f, 2.45f, 0.28f}, {x, 1.225f, -0.1f}, kSteel, kFacadeRange);
            wall.Part({3.4f, 0.2f, 1.65f}, {x, 2.55f, -0.77f}, kConcrete, kFacadeRange);
            wall.Part({3, 0.16f, 1.5f}, {x, 0.08f, -0.73f}, kConcrete, kFacadeRange);
            if (!residential || span < 14) continue;
            for (float side : {-1.0f, 1.0f}) {
                const float center = x + side * span * 0.27f;
                for (float floor = 3; floor + 2.8f <= height; floor += 3) {
                    wall.Part({3.3f, 0.16f, 1.1f}, {center, floor, -0.5f}, kConcrete, kBalconyRange);
                    wall.Part({3.3f, 0.92f, 0.11f}, {center, floor + 0.53f, -1.02f},
                              {0.27f, 0.39f, 0.46f, 1}, kBalconyRange);
                }
            }
        }
    }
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
        }
    }
    stage.Part({width + 1, 0.4f, depth + 1}, {0, 4, 0}, {0.09f, 0.34f, 0.36f, 1}, 3600);
    stage.Part({width, 0.18f, depth}, {0, 4.28f, 0}, kConcrete, 3600);
    stage.Part({0.25f, 3.8f, depth}, {width * 0.48f, 1.9f, 0}, kWood, 3600);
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
        for (size_t i = 1; i < line.points.size(); ++i) {
            if (DistanceSq(p, Closest(p, line.points[i - 1], line.points[i])) < radius * radius)
                return true;
        }
    }
    return false;
}
} // namespace

bool Game::AddStreetDetails(const dsim::CityBlock& block, const dsim::Mesh* box, float roadY)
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
    }

    // Одна слегка неровная крона на все деревья. Смещение зависит от нормали,
    // поэтому совпадает у дублированных вершин на шве сферы.
    auto sphere = dsim::MeshFactory::CreateSphere(12, 8);
    for (auto& vertex : sphere->GetVertices()) {
        const auto n = vertex.normal;
        const float radius = 0.5f + 0.047f * std::sin(12 * n.x + 8 * n.y + 17 * n.z);
        vertex.position = {n.x * radius, n.y * radius, n.z * radius};
    }
    const auto* crown = AddMesh(std::move(sphere));
    if (!crown) return false;
    // Фиксированный seed: при перезапуске рощи остаются на тех же местах.
    std::mt19937 random(27848989u); // OSM ID бульвара
    std::uniform_real_distribution<float> unit(0, 1);
    std::vector<Point> trees;
    const auto plant = [&](Point p) {
        // Проезжая часть с тротуарами занимает по 7 м с каждой стороны.
        if (NearLine(p, block.boulevards, 8.5f) || NearLine(p, block.paths, 2.2f)) return;
        for (const auto& building : block.buildings) {
            if (InPolygon(p, building.footprint, 4)) return;
        }
        for (const auto& bench : block.benches) {
            if (DistanceSq(p, {bench.x, bench.z}) < 4) return;
        }
        for (Point other : trees) {
            if (DistanceSq(p, other) < 25) return; // хотя бы 5 м между стволами
        }
        // Открытые места перед сценой и входом «Восхода».
        if (p.x > 78 && p.x < 103 && p.y > 37 && p.y < 55) return;
        if (p.x > 417 && p.x < 465 && p.y > -431 && p.y < -400) return;
        trees.push_back(p);
        const float size = 0.75f + 0.55f * unit(random);
        const float tone = unit(random);
        const XMFLOAT4 leaves {0.064f + tone * 0.14f, 0.21f + tone * 0.16f, 0.05f, 1};
        const auto placement = XMMatrixScaling(size, size, size) *
            XMMatrixRotationY(unit(random) * XM_2PI) * XMMatrixTranslation(p.x, 0, p.y);
        const Assembly tree {renderObjects_, box, placement};
        tree.Part({0.38f, 5, 0.38f}, {0, 2.5f, 0}, {0.16f, 0.085f, 0.04f, 1}, 1600);
        // Основной объём и две боковые ветви с общей геометрией кроны.
        for (int i = -1; i <= 1; ++i) {
            const auto scale = i == 0 ? XMMatrixScaling(5.3f, 7.2f, 5.3f)
                                      : XMMatrixScaling(3.9f, 4.5f, 4.2f);
            const auto world = scale * XMMatrixTranslation(i * 1.4f, i == 0 ? 6.7f : 5.1f, i * 0.67f)
                               * placement;
            renderObjects_.push_back({crown, world, {Surface::kLeaves, leaves}, 1600});
        }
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
                    plant({center.x - side * dz * 10, center.y + side * dx * 10});
                    if (sample % 3 != 0) continue;
                    // Стойка на краю тротуара, консоль над асфальтом.
                    const Point p {center.x - side * dz * 4.5f, center.y + side * dx * 4.5f};
                    if (NearLine(p, block.boulevards, 4)) continue;
                    const float yaw = std::atan2(side * dz, -side * dx);
                    const auto placement = XMMatrixRotationY(yaw) * XMMatrixTranslation(p.x, roadY, p.y);
                    const Assembly lamp {renderObjects_, box, placement};
                    lamp.Part({0.19f, 7.5f, 0.19f}, {0, 3.75f, 0}, kSteel, 650);
                    lamp.Part({0.15f, 0.15f, 2}, {0, 7.45f, 0.95f}, kSteel, 650);
                    lamp.Part({0.52f, 0.18f, 1.06f}, {0, 7.33f, 2}, kSteel, 650);
                    lamp.Part({0.46f, 0.13f, 0.96f}, {0, 7.18f, 2},
                              {1, 0.77f, 0.46f, 1}, 650, Surface::kLamp);
                    XMFLOAT3 light;
                    XMStoreFloat3(&light, XMVector3TransformCoord(XMVectorSet(0, 7.18f, 2, 1), placement));
                    lamps_.push_back(light);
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
            if (park || unit(random) < 0.12f) plant(p);
        }
    }
    dsim::LogWrite(dsim::LogLevel::Info,
        std::format("Street: {} trees, {} lamps", trees.size(), lamps_.size()));
    return true;
}

void Game::UpdateStreetLights(const FrameConstants& frame)
{
    StreetLights lights {};
    if (frame.daylight < 0.8f) {
        // Сохраняем восемь ближайших без выделения памяти и сортировки всей улицы.
        // В интервале 32–48 м гасим вклад перед выходом из списка.
        std::array<float, lights.size()> distances;
        distances.fill(48 * 48);
        const auto eye = XMLoadFloat3(&frame.cameraPosition);
        for (const auto& lamp : lamps_) {
            const float d2 = XMVectorGetX(XMVector3LengthSq(XMLoadFloat3(&lamp) - eye));
            if (d2 >= distances.back()) continue;
            size_t i = distances.size() - 1;
            while (i > 0 && distances[i - 1] > d2) {
                distances[i] = distances[i - 1];
                lights[i] = lights[i - 1];
                --i;
            }
            distances[i] = d2;
            const float fade = std::clamp((48 - std::sqrt(d2)) / 16, 0.0f, 1.0f);
            lights[i] = {lamp.x, lamp.y, lamp.z, fade * (1 - frame.daylight / 0.8f)};
        }
    }
    streetLightBuffer_.Update(&lights, sizeof(lights));
}

} // namespace game
