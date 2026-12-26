#include <Engine/Physics/DriveSimulation.h>

#include <cmath>
#include <cstdio>

int main()
{
    dsim::DriveSimulation car;
    const DirectX::XMFLOAT2 house[] = {{-10, 40}, {10, 40}, {10, 50}, {-10, 50}};
    if (!car.Init({0, 0, 0}, 0) || !car.AddBuilding(house, 10)) return 1;
    auto drive = [&](int frames, dsim::DriverInput input) {
        for (int i = 0; i < frames; ++i) car.Advance(1.f / 60, input);
        const auto pose = car.GetPose();
        DirectX::XMFLOAT3 p;
        DirectX::XMStoreFloat3(&p, pose.body.r[3]);
        std::printf("xyz %.2f %.2f %.2f, speed %.2f m/s, gear %d\n", p.x, p.y, p.z, pose.speed, pose.gear);
        return p;
    };
    const auto start = drive(60, {.brake = true});
    if (!(start.y > 0.45f && start.y < 0.65f)) return 2;
    drive(120, {.throttle = true});
    if (!(car.GetPose().speed > 4)) return 3;
    drive(120, {.brake = true});
    if (!(std::abs(car.GetPose().speed) < 0.5f)) return 4;
    car.ToggleReverse();
    drive(90, {.throttle = true});
    if (!(car.GetPose().speed < -1)) return 5;
    car.Reset();
    if (!(drive(150, {.throttle = true, .steer = 0.5f}).x > 1)) return 6;
    car.Reset();
    const auto impact = drive(420, {.throttle = true});
    // Передок упирается в ближнюю грань стены (половина толщины 8 см).
    const float expected = 40 - 0.08f - dsim::DriveSimulation::kFront;
    if (!(std::abs(impact.z - expected) < 0.1f && impact.y > 0.4f)) return 7;
}
