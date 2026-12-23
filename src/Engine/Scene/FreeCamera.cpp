#include "FreeCamera.h"

#include <algorithm>
#include <cmath>

#include <DirectXMath.h>

namespace dsim {

using namespace DirectX;

namespace {
constexpr float kTwoPi = 6.28318531f;
} // namespace

void FreeCamera::Look(float yawDelta, float pitchDelta)
{
    yaw_ += yawDelta;
    if (yaw_ >= kTwoPi) {
        yaw_ -= kTwoPi;
    }
    if (yaw_ < 0.0f) {
        yaw_ += kTwoPi;
    }

    pitch_ = std::clamp(pitch_ + pitchDelta, -kMaxPitch, kMaxPitch);
}

XMFLOAT3 FreeCamera::GetForward() const
{
    // Левосторонняя система, yaw вращает вокруг Y:
    //   yaw=0   -> вперёд по +Z,
    //   yaw рост -> поворот к +X (вправо для камеры, смотрящей в +Z).
    // Pitch поднимает/опускает взгляд от горизонта.
    const float cosPitch = std::cos(pitch_);
    return XMFLOAT3 {
        std::sin(yaw_) * cosPitch,
        std::sin(pitch_),
        std::cos(yaw_) * cosPitch,
    };
}

void FreeCamera::Move(const XMFLOAT3& direction, float deltaTime)
{
    const XMFLOAT3 forward = GetForward();

    // Правый вектор: единичный X, повёрнутый на yaw вокруг Y.
    // (Проверяется умножением: mul((1,0,0), RotationY(yaw)) = (cos, 0, -sin).)
    const XMFLOAT3 right {
        std::cos(yaw_),
        0.0f,
        -std::sin(yaw_),
    };

    // Forward берём С pitch — камера летит строго туда, куда смотрит.
    // Итого: мировое смещение = right*x + up*y + forward*z, всё * deltaTime.
    position_.x += (right.x * direction.x + forward.x * direction.z) * deltaTime;
    position_.y += (direction.y + forward.y * direction.z) * deltaTime;
    position_.z += (right.z * direction.x + forward.z * direction.z) * deltaTime;
}

XMMATRIX FreeCamera::GetViewMatrix() const
{
    // Цель = точка на расстоянии 1 перед камерой по направлению взгляда.
    // LookAt по позиции и цели эквивалентен явному сборку матрицы из
    // yaw/pitch, но переиспользует проверенный DirectXMath.
    const XMFLOAT3 forward = GetForward();
    const XMFLOAT3 target {
        position_.x + forward.x,
        position_.y + forward.y,
        position_.z + forward.z,
    };

    const XMVECTOR positionVec = XMLoadFloat3(&position_);
    const XMVECTOR targetVec = XMLoadFloat3(&target);
    const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    return XMMatrixLookAtLH(positionVec, targetVec, up);
}

} // namespace dsim