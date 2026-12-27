#include <Engine/Physics/DriveSimulation.h>
#include <Game/Weather.h>

#include <cmath>
#include <cstdio>

int main()
{
    game::Weather weather;
    const auto advanceWeather = [&](int seconds, float sun) {
        for (int i = 0; i < seconds * 60; ++i) weather.Advance(1.f / 60, sun);
    };
    weather.raining = true;
    advanceWeather(1, 1);
    if (!(weather.storm > 0 && weather.Rain() == 0 && weather.wetness == 0)) return 19;
    advanceWeather(3, 1);
    if (!(weather.Rain() > 0 && weather.Rain() < 1 && weather.wetness > 0 && weather.wetness < 1)) return 20;
    advanceWeather(12, 1);
    if (!(weather.Rain() == 1 && weather.wetness == 1)) return 21;
    weather.raining = false;
    advanceWeather(7, 1);
    if (!(weather.Rain() == 0 && weather.wetness > 0.9f && weather.wetness < 1)) return 22;
    auto night = weather;
    advanceWeather(80, 1);
    for (int i = 0; i < 80 * 60; ++i) night.Advance(1.f / 60, 0);
    if (!(weather.wetness == 0 && night.wetness > 0.5f && night.wetness < 1)) return 23;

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
    // Одинаковый разгон, затем торможение на участке с заданной влажностью.
    float previous = distance;
    for (float wetness : {0.5f, 1.f}) {
        car.Reset();
        for (int i = 0; i < 15 * 60 && car.GetPose().speed < kSpeed; ++i)
            car.Advance(1.f / 60, {.throttle = true});
        const auto initial = car.GetPose();
        if (!(std::abs(initial.speed - cruising.speed) < 0.05f)) return 24;
        for (int i = 0; i < 5 * 60; ++i)
            car.Advance(1.f / 60, {.brake = true}, wetness);
        const auto end = car.GetPose();
        const float braking = DirectX::XMVectorGetZ(end.body.r[3]) - DirectX::XMVectorGetZ(initial.body.r[3]);
        std::printf("80 km/h to rest, wetness %.2f: %.2f m\n", wetness, braking);
        if (!(std::abs(end.speed) < 0.1f && braking > previous + 1 && braking < 60)) return 25;
        previous = braking;
    }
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
