#include "Game.h"

#include <algorithm>
#include <cmath>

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

} // namespace game
