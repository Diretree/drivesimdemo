#include <Engine/Physics/DriveSimulation.h>

#include <cmath>
#include <cstdio>

int main()
{
    dsim::DriveSimulation car;
    const DirectX::XMFLOAT2 house[] = {{-10, 40}, {10, 40}, {10, 50}, {-10, 50}};
    if (!car.Init({0, 0, 0}, 0)) return 1;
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
    // Свободная прямая до добавления стены: торможение с 80 км/ч.
    constexpr float kSpeed = 80.f / 3.6f;
    for (int i = 0; i < 15 * 60 && car.GetPose().speed < kSpeed; ++i)
        car.Advance(1.f / 60, {.throttle = true});
    const auto cruising = car.GetPose();
    if (!(cruising.speed >= kSpeed && cruising.gear >= 2)) return 8;
    for (int i = 0; i < 4 * 60; ++i) {
        car.Advance(1.f / 60, {.brake = true});
        const auto pose = car.GetPose();
        if (i == 0 && cruising.speed - pose.speed > 0.05f) return 9;
        for (bool skidding : pose.skidding)
            if (skidding) return 10;
    }
    const auto stopped = car.GetPose();
    const float distance = DirectX::XMVectorGetZ(stopped.body.r[3]) -
                           DirectX::XMVectorGetZ(cruising.body.r[3]);
    std::printf("80 km/h to rest: %.2f m\n", distance);
    if (!(std::abs(stopped.speed) < 0.1f && distance > 24 && distance < 38)) return 11;
    car.Reset();
    if (!car.AddBuilding(house, 10)) return 1;
    const auto impact = drive(420, {.throttle = true});
    // Передок упирается в ближнюю грань стены (половина толщины 8 см).
    const float expected = 40 - 0.08f - dsim::DriveSimulation::kFront;
    if (!(std::abs(impact.z - expected) < 0.1f && impact.y > 0.4f)) return 7;

    // Поперечный бордюр: 6 см стенки и ещё 2 см фаски, за ним тротуар.
    // До кромки передним колёсам остаётся около 12 см свободного качения.
    car.Reset();
    const DirectX::XMFLOAT3 step[] = {
        {-4, 0, 1.65f}, {4, 0, 1.65f}, {-4, 0.06f, 1.65f}, {4, 0.06f, 1.65f},
        {-4, 0.08f, 1.67f}, {4, 0.08f, 1.67f}, {-4, 0.08f, 15}, {4, 0.08f, 15}};
    const uint32_t triangles[] = {0, 3, 1, 0, 2, 3, 2, 5, 3, 2, 4, 5, 4, 7, 5, 4, 6, 7};
    if (!car.AddRoad(step, triangles)) return 12;
    const auto blocked = drive(120, {.throttle = true, .throttleScale = 0.08f});
    if (!(blocked.z < 0.3f && std::abs(car.GetPose().speed) < 0.2f)) return 13;
    const auto climbed = drive(120, {.throttle = true});
    if (!(climbed.z > 3.5f && climbed.y > start.y + 0.05f)) return 14;

    // За бордюром — поперечное ограждение той же высоты и толщины, что у перехода.
    constexpr float kFenceZ = 12;
    if (!car.AddObstacle({0, 0.51f, kFenceZ}, {6, 0.86f, 0.06f}, 0)) return 15;
    const auto atFence = drive(90, {.throttle = true});
    const float stopZ = kFenceZ - 0.03f - dsim::DriveSimulation::kFront;
    if (!(std::abs(atFence.z - stopZ) < 0.1f && atFence.y > start.y)) return 16;

    // Тонкий ствол перед оградой должен остановить кузов на расстоянии радиуса.
    car.Reset();
    constexpr float kTreeZ = 8, kRadius = 0.17f;
    if (!car.AddTree({0, kTreeZ}, kRadius)) return 17;
    const auto atTree = drive(200, {.throttle = true});
    if (!(std::abs(atTree.z - (kTreeZ - kRadius - dsim::DriveSimulation::kFront)) < 0.1f)) return 18;
}
