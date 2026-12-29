#include "TimeOfDaySystem.h"
#include "Weather.h"

namespace game {
namespace {

float Smooth(float start, float end, float value)
{
    const float t = std::clamp((value - start) / (end - start), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

DirectX::XMFLOAT3 Direction(float elevation, float azimuth)
{
    const float horizontal = std::cos(elevation);
    return {horizontal * std::sin(azimuth), std::sin(elevation), horizontal * std::cos(azimuth)};
}

} // namespace

void TimeOfDaySystem::SetTimeOfDay(double hour)
{
    hour_ = std::fmod(hour, 24.0);
    if (hour_ < 0) hour_ += 24;
    // Условное равноденствие: восход в 6:00, закат в 18:00.
    sunElevation = 0.946f * std::cos((TimeOfDay() - 12) * DirectX::XM_2PI / 24);
}

void TimeOfDaySystem::Advance(float seconds)
{
    if (running) SetTimeOfDay(hour_ + seconds * timeScale / 3600.0);
}

EnvironmentState TimeOfDaySystem::Evaluate(const Weather& weather)
{
    using namespace DirectX;
    EnvironmentState state {};
    const float phase = (TimeOfDay() - 12) * XM_2PI / 24;
    // Сохраняем диагональное полуденное направление M8. Наклон лунной
    // орбиты относительно солнечной — 5°, полнолуние условно постоянное.
    const float azimuth = std::atan2(-0.4f, 0.6f) - phase;
    state.sun.direction = Direction(sunElevation, azimuth);
    state.moon.direction = Direction(-sunElevation - XMConvertToRadians(5.f) * std::cos(phase),
                                     azimuth + XM_PI);
    const float height = state.sun.direction.y;
    const float day = Smooth(-0.12f, 0.20f, height);
    state.daylight = day;
    const float clear = std::lerp(1.f, 0.22f, weather.storm);
    // Приближённые опорные цвета в линейном RGB: 2500, 4000 и 6500 K.
    const float kelvin = std::lerp(2500.f, 6500.f, Smooth(0.f, 0.55f, height));
    const float warm = Smooth(2500.f, 4000.f, kelvin);
    const float white = Smooth(4000.f, 6500.f, kelvin);
    state.sun.color = {1.f, 0.35f + 0.30f * warm + 0.35f * white,
                       0.06f + 0.32f * warm + 0.62f * white};
    state.sun.intensity = 0.8f * XM_PI * clear * Smooth(0.f, 0.12f, height);
    state.moon.color = {0.45f, 0.65f, 1.f};
    state.moon.intensity = 0.085f * clear * Smooth(0.04f, 0.22f, -height)
                         * Smooth(0.f, 0.08f, state.moon.direction.y);

    // В полосе переключения оба прямых источника уже погашены.
    if (height < -0.035f) lunar_ = true;
    if (height > -0.005f) lunar_ = false;
    state.lunar = lunar_;
    state.shadowStrength = lunar_ ? 0.45f * Smooth(0.04f, 0.20f, -height)
                                  : Smooth(0.f, 0.10f, height);
    state.pcfRadius = lunar_ ? 2.f : 1.65f;
    state.skyAmbient = {0.015f + 0.135f * day, 0.020f + 0.170f * day, 0.040f + 0.220f * day};
    state.ambientScale = std::lerp(0.85f, 1.f, day) * (1 - 0.15f * weather.storm);
    state.fogDensity = std::lerp(0.0011f - 0.00025f * day, 0.0024f, weather.Rain());
    state.fogColor = {0.03f + 0.77f * day, 0.04f + 0.85f * day, 0.08f + 0.92f * day};
    state.lampPower = 1 - Smooth(0.f, 0.8f, day * (1 - 0.4f * weather.storm));
    return state;
}

} // namespace game
