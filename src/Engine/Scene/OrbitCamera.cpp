#include "OrbitCamera.h"

#include <algorithm>
#include <cmath>

#include <DirectXMath.h>

namespace dsim {

using namespace DirectX;

namespace {
// Полный оборот в радианах — для reductions yaw (не обязательно, но
// числа в отладке остаются маленькими и понятными).
constexpr float kTwoPi = 6.28318531f;
} // namespace

void OrbitCamera::Orbit(float yawDelta, float pitchDelta)
{
    yaw_ += yawDelta;

    // Держим yaw в диапазоне [0, 2π). Математически не требуется
    // (sin/cos периодичны), но числа в отладчике приятнее.
    if (yaw_ >= kTwoPi) {
        yaw_ -= kTwoPi;
    }
    if (yaw_ < 0.0f) {
        yaw_ += kTwoPi;
    }

    // Pitch клампим: на ±90° LookAt вырождается (см. kMaxPitch).
    pitch_ = std::clamp(pitch_ + pitchDelta, -kMaxPitch, kMaxPitch);
}

void OrbitCamera::Zoom(float factor)
{
    // Мультипликативный зум: одно и то же «щелчок колеса» даёт одинаковый
    // относительный шаг и вблизи, и вдали (иначе зум «залипал» бы у цели).
    distance_ = std::clamp(distance_ * factor, kMinDistance, kMaxDistance);
}

void OrbitCamera::SetDistance(float distance)
{
    distance_ = std::clamp(distance, kMinDistance, kMaxDistance);
}

XMFLOAT3 OrbitCamera::GetPosition() const
{
    // Сферические координаты -> декартовы.
    // yaw вращает вокруг Y (yaw=0 — камера на +Z от цели),
    // pitch — угол высоты над плоскостью XZ.
    const float cosPitch = std::cos(pitch_);
    return {
        target_.x + distance_ * cosPitch * std::sin(yaw_),
        target_.y + distance_ * std::sin(pitch_),
        target_.z + distance_ * cosPitch * std::cos(yaw_),
    };

}

XMMATRIX OrbitCamera::GetViewMatrix() const
{
    const XMFLOAT3 position = GetPosition();
    const XMVECTOR positionVec = XMLoadFloat3(&position);
    const XMVECTOR targetVec = XMLoadFloat3(&target_);
    const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    return XMMatrixLookAtLH(positionVec, targetVec, up);
}

} // namespace dsim
