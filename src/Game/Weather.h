#pragma once

#include <algorithm>
#include <cmath>

namespace game {

// Доли от 0 до 1. Ускоренные времена переходов для коротких учебных заездов.
struct Weather
{
    bool raining = false;
    float storm = 0;
    float wetness = 0;

    float CloudSpeed() const { return std::lerp(7.5f, 12.f, storm); }

    float Rain() const
    {
        // Сначала набегают тучи, при прояснении капли прекращаются раньше.
        const float t = std::clamp((storm - 0.2f) / 0.8f, 0.f, 1.f);
        return t * t * (3 - 2 * t);
    }

    void Advance(float seconds, float sunHeight)
    {
        constexpr float kCloudSeconds = 6;
        constexpr float kSoakSeconds = 10;
        storm = std::clamp(storm + (raining ? seconds : -seconds) / kCloudSeconds, 0.f, 1.f);
        const float rain = Rain();
        const float sun = std::clamp(sunHeight / 0.8f, 0.f, 1.f);
        const float drySeconds = std::lerp(180.f, 75.f, sun * (1 - storm));
        const float rate = rain / kSoakSeconds - (1 - rain) / drySeconds;
        wetness = std::clamp(wetness + seconds * rate, 0.f, 1.f);
    }
};

} // namespace game
