#include "Camera.h"

namespace dsim {

DirectX::XMMATRIX Camera::GetViewMatrix() const
{
    // XMMatrixLookAtLH строит матрицу «взгляда» для левосторонней системы:
    // камера стоит в position_ и смотрит на target_.
    //
    // Нюанс: если направление взгляда параллельно вектору up (камера смотрит
    // строго вверх/вниз), матрица вырождается. Орбитальная и свободная камеры
    // (M2.2) клампят pitch в пределах ~±85°, чтобы этого избежать.
    const DirectX::XMVECTOR position = DirectX::XMLoadFloat3(&position_);
    const DirectX::XMVECTOR target = DirectX::XMLoadFloat3(&target_);
    const DirectX::XMVECTOR up = DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    return DirectX::XMMatrixLookAtLH(position, target, up);
}

DirectX::XMMATRIX Camera::GetProjectionMatrix(float aspect) const
{
    // Перспективная проекция: близкое больше дальнего, параллельные линии
    // сходятся в горизонте. fovY_ — вертикальный угол обзора в радианах.
    return DirectX::XMMatrixPerspectiveFovLH(fovY_, aspect, nearZ_, farZ_);
}

} // namespace dsim