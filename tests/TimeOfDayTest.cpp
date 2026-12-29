#include "Game/TimeOfDaySystem.h"
#include "Game/Weather.h"

#include <cstdio>

namespace {
bool Unit(const DirectX::XMFLOAT3& v)
{
    return std::abs(v.x*v.x + v.y*v.y + v.z*v.z - 1.f) < 1e-5f;
}
}

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #condition); return 1; } } while (false)

int main()
{
    game::TimeOfDaySystem clock;
    game::Weather weather;
    clock.SetTimeOfDay(24);
    CHECK(clock.TimeOfDay() == 0);
    clock.Advance(30);
    CHECK(clock.TimeOfDay() == 0);
    clock.running = true;
    clock.timeScale = -120;
    clock.Advance(30);
    CHECK(clock.TimeOfDay() == 23);
    clock.timeScale = 60;
    clock.Advance(90);
    CHECK(clock.TimeOfDay() == 0.5f);

    clock.SetTimeOfDay(12);
    const auto day = clock.Evaluate(weather);
    CHECK(!day.lunar && day.lampPower == 0 && day.shadowStrength == 1);
    weather.storm = 1;
    const auto rain = clock.Evaluate(weather);
    CHECK(rain.sun.intensity < day.sun.intensity && rain.fogDensity > day.fogDensity);
    weather.storm = 0;
    clock.SetTimeOfDay(0);
    const auto night = clock.Evaluate(weather);
    CHECK(night.lunar && night.lampPower == 1 && night.MainLight().intensity > 0);
    CHECK(night.shadowStrength < day.shadowStrength && night.pcfRadius > day.pcfRadius);

    for (int sign : {-1, 1}) {
        bool lunar = true;
        int switches = 0;
        for (int minute = 0; minute <= 1440; ++minute) {
            clock.SetTimeOfDay(sign * minute / 60.0);
            const auto state = clock.Evaluate(weather);
            CHECK(Unit(state.sun.direction) && Unit(state.moon.direction));
            if (lunar != state.lunar) {
                CHECK(state.shadowStrength == 0 && state.MainLight().intensity == 0);
                lunar = state.lunar;
                ++switches;
            }
        }
        CHECK(switches == 2);
    }
    // Внутри полосы гистерезиса направление зависит от предыдущего состояния.
    for (bool lunar : {true, false}) {
        clock.SetTimeOfDay(lunar ? 0 : 12);
        CHECK(clock.Evaluate(weather).lunar == lunar);
        for (float angle : {-0.01f, -0.03f, -0.01f}) {
            clock.sunElevation = angle;
            CHECK(clock.Evaluate(weather).lunar == lunar);
        }
    }
    return 0;
}
