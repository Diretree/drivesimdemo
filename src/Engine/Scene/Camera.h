#pragma once

// Камера: положение в сцене + матрицы view/projection.
//
// Камера переводит мировые координаты в координаты камеры (view-матрица),
// а затем в клип-пространство (projection-матрица). Это вторая половина
// конвейера MVP; первая (world-матрица объекта) живёт на стороне сцены.
//
// Система координат — левосторонняя (Direct3D): +X вправо, +Y вверх,
// +Z «вглубь» экрана.

#include <DirectXMath.h>

namespace dsim {

class Camera
{
public:
    virtual ~Camera() = default;

    // Матрица вида: мировое пространство -> пространство камеры.
    // Виртуальная: классы-наследники (OrbitCamera, FreeCamera) строят её
    // из своих углов/дистанций, базовый вариант — LookAt(position, target).
    [[nodiscard]] virtual DirectX::XMMATRIX GetViewMatrix() const;

    // Матрица проекции: пространство камеры -> клип-пространство (перспектива).
    // aspect = width/height ДОЛЖЕН совпадать с вьюпортом, иначе картинка вытянется.
    [[nodiscard]] DirectX::XMMATRIX GetProjectionMatrix(float aspect) const;

    void SetPosition(const DirectX::XMFLOAT3& position) { position_ = position; }
    void SetTarget(const DirectX::XMFLOAT3& target) { target_ = target; }

    // Вертикальный угол обзора (в радианах) — «широкий ли объект видит».
    void SetFieldOfView(float fovYRadians) { fovY_ = fovYRadians; }

    // Диапазон отсечения: всё ближе nearZ и дальше farZ отсекается.
    // близкий/дальний плечи влияют на точность depth buffer'а (см. теория M2).
    void SetClipRange(float nearZ, float farZ) { nearZ_ = nearZ; farZ_ = farZ; }

    // Возвращаем по значению: орбитальная камера вычисляет позицию из углов.
    [[nodiscard]] virtual DirectX::XMFLOAT3 GetPosition() const { return position_; }
    [[nodiscard]] const DirectX::XMFLOAT3& GetTarget() const { return target_; }

protected:
    DirectX::XMFLOAT3 position_ = { 0.0f, 0.0f, -5.0f };
    DirectX::XMFLOAT3 target_ = { 0.0f, 0.0f, 0.0f };

    // 60 градусов в радианах — «человеческий» угол обзора.
    // (XM_PIDIV3 — это #define, внутри namespace DirectX он недоступен.)
    float fovY_ = 1.0472f;
    float nearZ_ = 0.1f;
    float farZ_ = 200.0f;
};

} // namespace dsim
