#include <Engine/Render/ShadowCascades.h>

#include <cmath>
#include <cstdio>

namespace dsim {
namespace {

bool CheckSnapping()
{
    using namespace DirectX;
    // В зените ось X света совпадает с мировой. Пересекаем границу
    // текселя с обеих сторон нуля и отличаем floor от округления к ближайшему.
    const XMMATRIX projection = XMMatrixPerspectiveFovLH(1.0472f, 1.5f, 0.1f, 200);
    CascadeLayout layout {};
    for (float x : { 0.0f, 0.25f, 0.75f, 1.25f, -0.25f, -0.75f }) {
        const auto view = XMMatrixTranslation(-x * layout.worldTexels[0], 0, 0);
        const auto matrices = BuildShadowMatrices(view, projection, {0, 1, 0}, 24, kDemoShadowRange, layout);
        const float shift = XMVectorGetX(matrices[0].r[3]) * kShadowSize * 0.5f;
        if (shift != -std::floor(x)) return false;
    }
    return true;
}

bool CheckCascades(float aspect, float fov, float yaw, const DirectX::XMFLOAT3& sun,
                   float nearZ, float range)
{
    using namespace DirectX;
    const XMVECTOR eye = XMVectorSet(21, 7, -13, 1);
    const XMVECTOR direction = XMVectorSet(std::sin(yaw), -0.3f, std::cos(yaw), 0);
    const XMMATRIX view = XMMatrixLookToLH(eye, direction, XMVectorSet(0, 1, 0, 0));
    const XMMATRIX toWorld = XMMatrixInverse(nullptr, view);
    static_assert(kCascadeCount == 4 && kShadowSize == 2048);
    const XMMATRIX projection = XMMatrixPerspectiveFovLH(fov, aspect, nearZ, 3600.0f);
    CascadeLayout layout {};
    constexpr float kMargin = 24;
    const auto matrices = BuildShadowMatrices(view, projection, sun, kMargin, range, layout);
    if (layout.ends.back() != range) return false;
    for (std::size_t i = 0; i < kCascadeCount; ++i) {
        const double t = (i + 1) / 4.0;
        const double split = 0.25 * (nearZ + t * (range - nearZ)) +
                             0.75 * nearZ * std::pow(range / nearZ, t);
        // Для городских камер у земли полная геометрия занимает первые два каскада.
        double expected = i == 0 && nearZ < 24 && split > 24 ? 24 : split;
        if (i == 1 && range == kCityShadowRange && nearZ < 24) expected = 120;
        const float previous = i ? layout.ends[i-1] : nearZ;
        if (std::abs(layout.ends[i] - expected) > 0.001 ||
            std::abs(layout.blendStarts[i] - (0.9 * expected + 0.1 * previous)) > 0.001 ||
            !(layout.worldTexels[i] > 0)) return false;
        // Проекция начала мира должна попадать на сетку текселей при любом
        // положении камеры. Допускаем погрешность 0,001 текселя для float.
        const XMVECTOR origin = XMVector3TransformCoord(XMVectorZero(), matrices[i]);
        for (float axis : { XMVectorGetX(origin), XMVectorGetY(origin) }) {
            const float pixel = (1.0f + axis) * 0.5f * kShadowSize;
            if (std::abs(pixel - std::round(pixel)) > 0.001f) {
                std::printf("Grid: layer %zu, pixel %.7f\n", i, pixel);
                return false;
            }
        }
        // Обе границы перекрытия и дальняя плоскость, включая запас под фильтр.
        constexpr float kLimit = 1.0f - 8.0f / kShadowSize;
        for (float z : { i ? layout.blendStarts[i-1] : nearZ, previous, layout.ends[i] }) {
            const float y = z * std::tan(fov * 0.5f);
            const float x = y * aspect;
            for (float u : { -x, x }) {
                for (float v : { -y, y }) {
                    const XMVECTOR point = XMVectorSet(u, v, z, 1);
                    const XMVECTOR clip = XMVector3TransformCoord(point, toWorld * matrices[i]);
                    const XMVECTOR caster = XMVector3TransformCoord(point, toWorld) + XMLoadFloat3(&sun) * kMargin;
                    if (XMVectorGetZ(XMVector3TransformCoord(caster, matrices[i])) < 0) return false;
                    if (!(std::abs(XMVectorGetX(clip)) <= kLimit &&
                          std::abs(XMVectorGetY(clip)) <= kLimit &&
                          XMVectorGetZ(clip) >= 0.0f && XMVectorGetZ(clip) <= 1.0f)) {
                        std::printf("Coverage: layer %zu, xyz %.7f %.7f %.7f\n", i,
                                    XMVectorGetX(clip), XMVectorGetY(clip), XMVectorGetZ(clip));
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
    if (!dsim::CheckSnapping()) {
        std::printf("Sub-texel movement check failed\n");
        return 1;
    }
    // Зенит, низкое солнце и боковое освещение; узкое и широкое окна.
    constexpr DirectX::XMFLOAT3 kDirections[] = { { 0, 1, 0 }, { 1, 0, 0 }, { -0.6f, 0.8f, 0 } };
    for (const auto& sun : kDirections) {
        for (float aspect : { 0.5f, 1.0f, 16.0f / 9.0f, 3.0f }) {
            for (float fov : { 0.7f, 1.0472f, 1.5f }) {
                for (float yaw : { 0.0f, 0.8f, 2.3f, 3.9f }) {
                    if (!dsim::CheckCascades(aspect, fov, yaw, sun, 0.1f, dsim::kDemoShadowRange) ||
                        !dsim::CheckCascades(aspect, fov, yaw, sun, 0.15f, dsim::kCityShadowRange) ||
                        !dsim::CheckCascades(aspect, fov, yaw, sun, 1.0f, dsim::kCityShadowRange)) {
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
