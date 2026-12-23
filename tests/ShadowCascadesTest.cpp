#include <Engine/Render/ShadowCascades.h>

#include <cmath>
#include <cstdio>

namespace dsim {
namespace {

bool CheckCascades(float aspect, float fov, float yaw, const DirectX::XMFLOAT3& sun)
{
    using namespace DirectX;
    const XMVECTOR eye = XMVectorSet(21, 7, -13, 1);
    const XMVECTOR direction = XMVectorSet(std::sin(yaw), -0.3f, std::cos(yaw), 0);
    const XMMATRIX view = XMMatrixLookToLH(eye, direction, XMVectorSet(0, 1, 0, 0));
    const XMMATRIX toWorld = XMMatrixInverse(nullptr, view);
    const XMMATRIX projection = XMMatrixPerspectiveFovLH(fov, aspect, 0.1f, 200.0f);
    const auto matrices = BuildShadowMatrices(view, projection, sun);
    for (std::size_t i = 0; i < kCascadeCount; ++i) {
        // Проекция начала мира должна попадать на сетку текселей при любом
        // положении камеры. Допускаем погрешность 0,001 текселя для float.
        const XMVECTOR origin = XMVector3TransformCoord(XMVectorZero(), matrices[i]);
        for (float axis : { XMVectorGetX(origin), XMVectorGetY(origin) }) {
            const float pixel = (1.0f + axis) * 0.5f * kShadowSize;
            if (std::abs(pixel - std::round(pixel)) > 0.001f) {
                return false;
            }
        }
        // Проверяем все восемь углов объёма от near до конца каскада.
        // Два текселя запаса нужны для ядра PCF и линейной фильтрации.
        constexpr float kLimit = 1.0f - 4.0f / kShadowSize;
        for (float z : { 0.1f, kCascadeEnds[i] }) {
            const float y = z * std::tan(fov * 0.5f);
            const float x = y * aspect;
            for (float u : { -x, x }) {
                for (float v : { -y, y }) {
                    const XMVECTOR point = XMVectorSet(u, v, z, 1);
                    const XMVECTOR clip = XMVector3TransformCoord(point, toWorld * matrices[i]);
                    if (!(std::abs(XMVectorGetX(clip)) <= kLimit &&
                          std::abs(XMVectorGetY(clip)) <= kLimit &&
                          XMVectorGetZ(clip) >= 0.0f && XMVectorGetZ(clip) <= 1.0f)) {
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

} // namespace
} // namespace dsim

int main()
{
    // Зенит, низкое солнце и боковое освещение; узкое и широкое окна.
    constexpr DirectX::XMFLOAT3 kDirections[] = { { 0, 1, 0 }, { 1, 0, 0 }, { -0.6f, 0.8f, 0 } };
    for (const auto& sun : kDirections) {
        for (float aspect : { 0.5f, 1.0f, 16.0f / 9.0f, 3.0f }) {
            for (float fov : { 0.7f, 1.0472f, 1.5f }) {
                for (float yaw : { 0.0f, 0.8f, 2.3f, 3.9f }) {
                    if (!dsim::CheckCascades(aspect, fov, yaw, sun)) {
                        std::printf("Cascade check failed: aspect=%f fov=%f yaw=%f sun=(%f,%f,%f)\n",
                                    aspect, fov, yaw, sun.x, sun.y, sun.z);
                        return 1;
                    }
                }
            }
        }
    }
    return 0;
}
