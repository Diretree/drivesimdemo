#pragma once

#include <Engine/Assets/CityData.h>
#include <Engine/Assets/MeshFactory.h>
#include <cmath>

namespace game {

inline constexpr float kStreetY = 0.10f;
inline constexpr float kDrivewayY = 0.09f;
inline constexpr float kSignalCycle = 48.f;

enum class Light { kRed, kYellow, kGreen };

// Над аркой высотой в один этаж оставляем четыре жилых. Перекрытие
// заходит на стены обоих крыльев на 12,5 см, закрывая стык.
struct PassageTop
{
    DirectX::XMFLOAT3 center, size;
    float yaw;

    explicit PassageTop(const dsim::CityPolyline& road)
    {
        const auto a = road.points.front(), b = road.points.back();
        center = {(a.x+b.x)/2, 9.f, (a.y+b.y)/2};
        size = {road.passageWidth+0.25f, 12.f, std::hypot(b.x-a.x, b.y-a.y)};
        yaw = std::atan2(b.x-a.x, b.y-a.y);
    }
};

struct MapBarrier
{
    DirectX::XMFLOAT3 center;
    float width, yaw;
    static constexpr float kDepth = 0.6f;

    MapBarrier(DirectX::XMFLOAT2 a, DirectX::XMFLOAT2 b)
        : center {(a.x+b.x)/2, 0.55f, (a.y+b.y)/2},
          width(std::hypot(b.x-a.x, b.y-a.y) + 1), yaw(std::atan2(a.y-b.y, b.x-a.x)) {}
};

// Две фазы по 24 с: 19 зелёного, 3 жёлтого и 2 общего красного.
inline Light SignalLight(float time, bool transverse)
{
    const float t = std::fmod(time + (transverse ? kSignalCycle / 2 : 0), kSignalCycle);
    return t < 19 ? Light::kGreen : t < 22 ? Light::kYellow : Light::kRed;
}

std::vector<dsim::RoadAccess> BoulevardAccesses(const std::vector<DirectX::XMFLOAT2>& route,
                                              const std::vector<dsim::CityPolyline>& roads);

} // namespace game
