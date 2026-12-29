#include "ShadowCascades.h"

#include <algorithm>
#include <cmath>

namespace dsim {

ShadowMatrices BuildShadowMatrices(const DirectX::XMMATRIX& view,
                                   const DirectX::XMMATRIX& projection,
                                   const DirectX::XMFLOAT3& toSun,
                                   float casterMargin, float range, CascadeLayout& layout)
{
    using namespace DirectX;
    // Оси света фиксированы в мире. При солнце в зените берём запасную ось up.
    const XMVECTOR up = toSun.x == 0 && toSun.z == 0
        ? XMVectorSet(0, 0, 1, 0) : XMVectorSet(0, 1, 0, 0);
    const XMMATRIX lightView = XMMatrixLookToLH(XMVectorZero(), XMVectorNegate(XMLoadFloat3(&toSun)), up);
    const XMMATRIX cameraToWorld = XMMatrixInverse(nullptr, view);

    // На глубине d полуширина и полувысота сечения равны d/P00 и d/P11.
    // Для PerspectiveFovLH ближняя плоскость соответствует clip.z = 0.
    const float nearZ = -XMVectorGetZ(projection.r[3]) / XMVectorGetZ(projection.r[2]);
    const float halfWidth = 1.0f / XMVectorGetX(projection.r[0]);
    const float halfHeight = 1.0f / XMVectorGetY(projection.r[1]);
    const float diagonalSq = halfWidth * halfWidth + halfHeight * halfHeight;
    constexpr float kLambda = 0.75f;
    constexpr float kBlend = 0.10f;
    ShadowMatrices matrices;
    for (std::size_t i = 0; i < kCascadeCount; ++i) {
        const float t = static_cast<float>(i + 1) / kCascadeCount;
        float end = i + 1 == kCascadeCount ? range :
            std::lerp(std::lerp(nearZ, range, t), nearZ * std::pow(range / nearZ, t), kLambda);
        constexpr float kFirstCascadeLimit = 24.0f; // метры вокруг машины
        if (i == 0 && nearZ < kFirstCascadeLimit)
            end = (std::min)(end, kFirstCascadeLimit);
        constexpr float kCitySecondCascadeLimit = 120.0f;
        if (i == 1 && range == kCityShadowRange && layout.ends[0] < kCitySecondCascadeLimit)
            end = (std::min)(end, kCitySecondCascadeLimit);
        layout.ends[i] = end;
        layout.blendStarts[i] = std::lerp(end, i ? layout.ends[i - 1] : nearZ, kBlend);
        const float start = i ? layout.blendStarts[i - 1] : nearZ;
        // Уравниваем расстояния до ближнего и дальнего углов. Для широкого
        // FOV оптимальный центр совпадает с центром дальнего сечения.
        const float centerZ = (std::min)(end, 0.5f * (start + end) * (1 + diagonalSq));
        const XMVECTOR centerWS = XMVector3TransformCoord(XMVectorSet(0, 0, centerZ, 1),
                                                         cameraToWorld);
        const XMVECTOR centerLS = XMVector3TransformCoord(centerWS, lightView);
        // С каждой стороны: привязка (1), normal offset (1), PCF (2) и билинейная выборка (1).
        constexpr float kBorder = 5.0f;
        const float radius = std::sqrt(end * end * diagonalSq + (end-centerZ)*(end-centerZ))
                           * kShadowSize / (kShadowSize - 2 * kBorder);
        const float step = 2.0f * radius / kShadowSize;
        layout.worldTexels[i] = step;
        const float x = std::floor(XMVectorGetX(centerLS) / step);
        const float y = std::floor(XMVectorGetY(centerLS) / step);
        const float z = XMVectorGetZ(centerLS);
        // В сторону солнца оставляем место для объектов за границей видимого
        // объёма, которые ещё могут бросать тень на площадку (casterMargin —
        // обоснование в комментарии к объявлению).
        XMMATRIX lightProj = XMMatrixOrthographicLH(
            2 * radius, 2 * radius, z - radius - casterMargin, z + radius);
        // Сдвиг в NDC напрямую из целых текселей: при сложении и вычитании
        // радиуса в мировых координатах терялись младшие биты смещения.
        constexpr float kNdcStep = 2.f / kShadowSize;
        lightProj.r[3] = XMVectorSetX(lightProj.r[3], -x * kNdcStep);
        lightProj.r[3] = XMVectorSetY(lightProj.r[3], -y * kNdcStep);
        matrices[i] = lightView * lightProj;
    }
    return matrices;
}

} // namespace dsim
