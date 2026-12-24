#pragma once

// Орбитальная камера: вращается вокруг точки-цели (сферические координаты).
//
// Состояние: цель (точка, в которую смотрим), дистанция, yaw (угол вокруг Y)
// и pitch (угол высоты от горизонта). Позиция камеры вычисляется из
// сферических координат каждый кадр — «дрейфа» нет: цель всегда в центре
// экрана, а камера скользит по сфере вокруг неё.
//
// Управление (перевод ввода в вызовы делает игра, см. Game::HandleCameraInput):
//   перетаскивание мышью -> Orbit(yawDelta, pitchDelta)
//   колесо                -> Zoom(factor)
//
// Система координат левосторонняя (Direct3D): при yaw=0, pitch=0 камера
// стоит на оси +Z от цели и смотрит на неё вдоль -Z.

#include <Engine/Scene/Camera.h>

namespace dsim {

class OrbitCamera : public Camera
{
public:
    // Повернуть вокруг цели. Дельты — в радианах (игра переводит пиксели).
    void Orbit(float yawDelta, float pitchDelta);

    // Зум: умножить дистанцию на factor (<1 — ближе, >1 — дальше).
    // Дистанция зажата, чтобы не провалиться в цель и не улететь в бесконечность.
    void Zoom(float factor);

    void SetDistance(float distance);

    [[nodiscard]] float GetDistance() const { return distance_; }
    [[nodiscard]] float GetYaw() const { return yaw_; }
    [[nodiscard]] float GetPitch() const { return pitch_; }

    // Матрица вида строится из сферических координат (см. Camera).
    [[nodiscard]] DirectX::XMMATRIX GetViewMatrix() const override;
    [[nodiscard]] DirectX::XMFLOAT3 GetPosition() const override;

private:
    // Минимум задан ближней плоскостью камер: в городском режиме near = 1.0 м
    // (см. Game::BuildScene), иначе при максимальном зуме цель ушла бы за
    // ближнюю отсечку. Максимум — под габариты квартала (~1.1 км).
    static constexpr float kMinDistance = 1.5f;
    static constexpr float kMaxDistance = 2500.0f;

    // Пик ~85°: на ±90° направление взгляда параллельно вектору up,
    // и XMMatrixLookAtLH вырождается (деление на нулевую длину).
    static constexpr float kMaxPitch = 1.4835f;

    float yaw_ = 0.0f;
    float pitch_ = 0.35f;  // лёгкий вид сверху — сцена читается лучше
    float distance_ = 10.0f;
};

} // namespace dsim
