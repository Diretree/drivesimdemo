#pragma once

#include <DirectXMath.h>

namespace game {

struct Weather;

struct DirectionalLight
{
    DirectX::XMFLOAT3 direction;
    DirectX::XMFLOAT3 color;
    float intensity;
};

struct EnvironmentState
{
    DirectionalLight sun, moon;
    DirectX::XMFLOAT3 skyAmbient, fogColor;
    float daylight, ambientScale, fogDensity, lampPower;
    float shadowStrength, pcfRadius;
    bool lunar;

    const DirectionalLight& MainLight() const { return lunar ? moon : sun; }
};

class TimeOfDaySystem
{
public:
    bool running = false;
    float timeScale = 120.f; // игровых секунд за реальную; сутки за 12 минут
    float sunElevation = 0.946f; // в демо и профиле задаётся вручную

    float TimeOfDay() const { return static_cast<float>(hour_); }
    void SetTimeOfDay(double hour);
    void Advance(float seconds);
    EnvironmentState Evaluate(const Weather& weather);

private:
    double hour_ = 12;
    bool lunar_ = false;
};

} // namespace game
