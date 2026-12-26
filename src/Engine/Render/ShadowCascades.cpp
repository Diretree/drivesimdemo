#include "ShadowCascades.h"

#include <cmath>

namespace dsim {

ShadowMatrices BuildShadowMatrices(const DirectX::XMMATRIX& view,
                                   const DirectX::XMMATRIX& projection,
                                   const DirectX::XMFLOAT3& toSun,
                                   float casterMargin,
                                   const std::array<float, kCascadeCount>& ends)
{
    using namespace DirectX;
    // Оси света фиксированы в мире. При солнце в зените берём запасную ось up.
    const XMVECTOR up = std::abs(toSun.y) > 0.99f
        ? XMVectorSet(0, 0, 1, 0) : XMVectorSet(0, 1, 0, 0);
    const XMMATRIX lightView = XMMatrixLookToLH(XMVectorZero(), XMVectorNegate(XMLoadFloat3(&toSun)), up);
    const XMMATRIX cameraToLight = XMMatrixInverse(nullptr, view) * lightView;

    // На глубине d полуширина и полувысота сечения равны d/P00 и d/P11.
    // Сфера с центром на d/2 и радиусом до дальнего угла вмещает весь
    // участок от камеры до d, включая область перехода с предыдущего слоя.
    const float halfWidth = 1.0f / XMVectorGetX(projection.r[0]);
    const float halfHeight = 1.0f / XMVectorGetY(projection.r[1]);
    const float radiusAtUnitDepth = std::sqrt(halfWidth * halfWidth + halfHeight * halfHeight + 0.25f);
    ShadowMatrices matrices;
    for (std::size_t i = 0; i < kCascadeCount; ++i) {
        const float distance = ends[i];
        const XMVECTOR center = XMVector3TransformCoord(XMVectorSet(0, 0, distance * 0.5f, 1),
                                                        cameraToLight);
        // Запас в три текселя с каждого края для округления центра и PCF.
        const float radius = distance * radiusAtUnitDepth * kShadowSize / (kShadowSize - 6.0f);
        const float step = 2.0f * radius / kShadowSize;
        const float x = std::round(XMVectorGetX(center) / step) * step;
        const float y = std::round(XMVectorGetY(center) / step) * step;
        const float z = XMVectorGetZ(center);
        // В сторону солнца оставляем место для объектов за границей видимого
        // объёма, которые ещё могут бросать тень на площадку (casterMargin —
        // обоснование в комментарии к объявлению).
        matrices[i] = lightView * XMMatrixOrthographicOffCenterLH(
            x - radius, x + radius, y - radius, y + radius,
            z - radius - casterMargin, z + radius);
    }
    return matrices;
}

} // namespace dsim
