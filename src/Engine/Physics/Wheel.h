#pragma once

#include "DriveSimulation.h"

#include <algorithm>
#include <cmath>

namespace dsim {

struct Wheel
{
    static constexpr float kStep = 1.f / 240;
    static constexpr float kMass = 1335; // кг, весь автомобиль
    static constexpr float kRestLoad = kMass * 9.81f / 4;
    static constexpr float kTravel = 0.24f;
    static constexpr float kRadius = DriveSimulation::kWheelRadius;

    float compression = kTravel / 2;
    float load = 0;
    float omega = 0;
    float spin = 0;
    float slip = 0;
    float angle = 0;
    float fx = 0, fy = 0; // вдоль колеса и вправо

    void Suspend(float length, bool grounded)
    {
        constexpr float kSpring = kRestLoad / (kTravel / 2);
        constexpr float kBump = 2500, kRebound = 3500; // Н·с/м
        const float next = grounded ? std::clamp(kTravel - length, 0.f, kTravel) : 0;
        const float rate = (next - compression) / kStep;
        compression = next;
        load = grounded ? std::max(0.f, kSpring * next + (rate > 0 ? kBump : kRebound) * rate) : 0;
    }

    static void Stabilize(Wheel& left, Wheel& right, float stiffness)
    {
        // Перенос между колёсами сохраняет сумму реакций и не тянет дорогу вверх.
        const float delta = std::clamp(stiffness * (left.compression - right.compression),
                                       -left.load, right.load);
        left.load += delta;
        right.load -= delta;
    }

    static float Magic(float s, float stiffness, float shape)
    {
        constexpr float kCurvature = 0.5f;
        const float x = stiffness * s;
        return std::sin(shape * std::atan(x - kCurvature * (x - std::atan(x))));
    }

    void Roll(float forward, float lateral, float drive, float brake, bool handbrake, float wetness)
    {
        constexpr float kInertia = 1.f; // кг·м²
        constexpr float kDtOverI = kStep / kInertia;
        // Оценочные пики для асфальта. Один предел для разгона, поворота и торможения.
        constexpr float kDry = 1.05f, kWet = 0.72f;
        const float grip = std::lerp(kDry, kWet, wetness) * std::sqrt(load * kRestLoad);
        const float speed = std::max(std::abs(forward), 1.5f); // сглаживание у остановки
        angle = std::atan2(lateral, speed);
        const float lateralFraction = -Magic(std::clamp(angle, -0.35f, 0.35f), 14.f, 1.9f);
        const float side = grip * lateralFraction;
        // Упрощённое ограничение тормоза по доступному сцеплению до пика
        // кривой. Ручник обходит ограничитель и может заблокировать ось.
        const float limit = 0.94f * grip * kRadius / std::sqrt(1 + lateralFraction * lateralFraction);
        const float torque = handbrake ? 1200.f : std::min(brake, limit);
        const float freeOmega = omega + (drive - 0.35f * omega) * kDtOverI;
        auto rotation = [&](float force) {
            const float w = freeOmega - force * kRadius * kDtOverI;
            const float stop = torque * kDtOverI;
            return w - std::clamp(w, -stop, stop);
        };
        // Неявный шаг: сила зависит от конечной скорости, а та — от силы.
        // Делим интервал пополам, чтобы жёсткая шина не раскачивала колесо.
        float low = rotation(grip), high = rotation(-grip);
        for (int i = 0; i < 16; ++i) {
            const float w = (low + high) / 2;
            slip = (w * kRadius - forward) / speed;
            fx = grip * Magic(std::clamp(slip, -1.f, 1.f), 14.6f, 1.65f);
            fy = side;
            const float total = std::sqrt(fx * fx + fy * fy);
            if (total > grip) {
                fx *= grip / total;
                fy *= grip / total;
            }
            const float next = rotation(fx);
            if (next >= w) low = w;
            if (next <= w) high = w;
            if (low == high) break;
        }
        omega = (low + high) / 2;
        spin = std::remainder(spin + omega * kStep, DirectX::XM_2PI);
    }
};

} // namespace dsim
