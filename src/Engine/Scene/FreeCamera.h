#pragma once

// Свободная камера («fly-cam»): позиция в мире + ориентация (yaw/pitch).
//
// WASD двигает камеру относительно направления взгляда, мышь вращает.
// Классическая камера наблюдателя/FPS. В M9 появится chase-камера машины,
// а свободная останется для отладки сцены.
//
// Позиция хранится в унаследованном поле Camera::position_; ориентация —
// в yaw_/pitch_ (углы, а не матрица: интерполяция и клампинг тривиальны).

#include <Engine/Scene/Camera.h>

#include <DirectXMath.h>

namespace dsim {

class FreeCamera : public Camera
{
public:
    // Повернуть ориентацию на дельты мыши (радианы). Pitch клампится ±85°.
    void Look(float yawDelta, float pitchDelta);

    // Движение в локальных координатах камеры (скорость умножается на
    // deltaTime внутри):
    //   direction.x — стрейф (вправо +),
    //   direction.y — вверх/вниз,
    //   direction.z — вперёд ВДОЛЬ взгляда (с учётом pitch: летим туда,
    //                 куда смотрим, — поведение fly-cam).
    void Move(const DirectX::XMFLOAT3& direction, float deltaTime);

    // Матрица вида: LookAt от позиции вдоль forward(yaw, pitch).
    [[nodiscard]] DirectX::XMMATRIX GetViewMatrix() const override;

    [[nodiscard]] float GetYaw() const { return yaw_; }
    [[nodiscard]] float GetPitch() const { return pitch_; }

private:
    // Пик ~85° — см. OrbitCamera::kMaxPitch (та же причина: вырождение LookAt).
    static constexpr float kMaxPitch = 1.4835f;

    // Forward-вектор из yaw/pitch (левая система: yaw=0 -> вперёд +Z).
    [[nodiscard]] DirectX::XMFLOAT3 GetForward() const;

    float yaw_ = 0.0f;
    float pitch_ = 0.0f;
};

} // namespace dsim