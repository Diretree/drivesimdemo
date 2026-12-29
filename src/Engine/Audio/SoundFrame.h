#pragma once

#include <DirectXMath.h>
#include <algorithm>
#include <cmath>

namespace dsim {

// Один голос на группу похожих источников. Суммируем энергию слева и
// справа, ограничивая громкость в плотной роще без скачков между деревьями.
struct SpatialMix
{
    float energy = 0;
    float balance = 0;

    void Add(DirectX::XMFLOAT3 delta, DirectX::XMFLOAT3 right, float radius)
    {
        const float d2 = delta.x*delta.x + delta.y*delta.y + delta.z*delta.z;
        if (d2 >= radius * radius) return;
        const float pan = (delta.x*right.x + delta.y*right.y + delta.z*right.z) / std::sqrt(d2 + 1);
        const float distance = d2 / (radius * radius);
        const float gain = (1 - distance) / (1 + 12 * distance);
        energy += gain * gain;
        balance += gain * gain * pan;
    }

    float Gain() const { return std::sqrt(energy / (1 + energy)); }
    float Pan() const { return energy > 0 ? std::clamp(balance / energy, -1.f, 1.f) : 0; }
};

struct SoundFrame
{
    SpatialMix city, leaves, birds;
    float rpm = 0, speed = 0, vehicle = 0;
    float rain = 0, wetness = 0, daylight = 0, gust = 0;
    float pavement = 0, ground = 0; // доли нагруженных колёс от общего числа
    bool accelerating = false;
    bool audible = false;
    float throttle = -1.f; // 0..1; если педаль не передана, используем accelerating

    float Rolling() const { return vehicle * std::clamp(std::abs(speed) / 22.f, 0.f, 1.f); }
    float Spray() const { return Rolling() * pavement * wetness; }
    float BirdGain() const { return birds.Gain() * daylight * (1 - rain); }
};

} // namespace dsim
