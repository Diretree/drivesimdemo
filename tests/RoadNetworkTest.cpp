#include <Game/RoadNetwork.h>
#include <Engine/Physics/DriveSimulation.h>

int main()
{
    using game::Light;
    using game::SignalLight;
    if (SignalLight(19, false) != Light::kYellow || SignalLight(22, false) != Light::kRed ||
        SignalLight(24, true) != Light::kGreen || SignalLight(48, false) != Light::kGreen) return 1;
    for (float t = 0; t < game::kSignalCycle; t += 0.25f)
        if (SignalLight(t, false) != Light::kRed && SignalLight(t, true) != Light::kRed) return 2;

    dsim::CityBlock block;
    if (!dsim::LoadCityBlock(L"assets/city/block.json", block) || block.boundary.size() != 4 ||
        block.roads.empty() || block.signals.empty()) return 3;
    for (const auto& road : block.roads)
        if (road.width < 3 || road.points.size() < 2) return 4;
    for (const auto& s : block.signals)
        if (std::abs(std::hypot(s.direction.x, s.direction.y)-1) > 0.001f) return 5;

    // Направляем машину изнутри перпендикулярно каждой стороне карты.
    for (size_t i = 0; i < block.boundary.size(); ++i) {
        const game::MapBarrier wall(block.boundary[i], block.boundary[(i+1)%block.boundary.size()]);
        const float dx = std::sin(wall.yaw), dz = std::cos(wall.yaw);
        dsim::DriveSimulation car;
        if (!car.Init({wall.center.x+30*dx, 0, wall.center.z+30*dz}, wall.yaw + DirectX::XM_PI) ||
            !car.AddObstacle(wall.center, {wall.width, 3, game::MapBarrier::kDepth}, wall.yaw)) return 6;
        for (int step = 0; step < 360; ++step) car.Advance(1.f/60, {.throttle = true});
        const auto p = car.GetPose().body.r[3];
        const float distance = (DirectX::XMVectorGetX(p)-wall.center.x)*dx +
                               (DirectX::XMVectorGetZ(p)-wall.center.z)*dz;
        if (!(distance > 2.2f && distance < 2.8f)) return 7;
    }

    // У старого контура 6А стена перегораживала проезд во двор.
    int passed = 0;
    for (const auto& road : block.roads) {
        if (!road.passageWidth) continue;
        const game::PassageTop top(road);
        const auto a = road.points.front();
        const float dx = std::sin(top.yaw), dz = std::cos(top.yaw);
        dsim::DriveSimulation car;
        if (!car.Init({a.x-5*dx, game::kDrivewayY, a.y-5*dz}, top.yaw) ||
            !car.AddObstacle(top.center, top.size, top.yaw)) return 8;
        int wings = 0;
        for (const auto& building : block.buildings) {
            if (building.id != 1764948) continue;
            if (!car.AddBuilding(building.footprint, block.defaultBuildingHeight)) return 9;
            ++wings;
        }
        for (int step = 0; step < 300; ++step) car.Advance(1.f/60, {.throttle = true});
        const auto p = car.GetPose().body.r[3];
        const float travel = (DirectX::XMVectorGetX(p)-a.x)*dx + (DirectX::XMVectorGetZ(p)-a.y)*dz;
        if (wings != 2 || !(travel > top.size.z + dsim::DriveSimulation::kRear)) return 10;
        ++passed;
    }
    if (passed != 2) return 11;
}
