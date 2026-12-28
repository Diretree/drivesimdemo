#include <Engine/Render/TemporalSampling.h>

#include <cmath>
#include <cstdio>
#include <initializer_list>

namespace {
bool Near(float a, float b, float tolerance = 0.00001f)
{
    return std::abs(a - b) <= tolerance;
}
}

int main()
{
    using namespace DirectX;
    for (uint64_t frame = 0; frame < 8; ++frame) {
        const auto jitter = dsim::TemporalJitter(frame);
        const auto repeat = dsim::TemporalJitter(frame + 8);
        if (!(jitter.x >= -0.5f && jitter.x <= 0.5f &&
              jitter.y >= -0.5f && jitter.y <= 0.5f &&
              jitter.x == repeat.x && jitter.y == repeat.y)) return 1;
        for (const auto size : {XMUINT2{2560, 1440}, XMUINT2{1280, 720}}) {
            const auto projection = XMMatrixPerspectiveFovLH(1.0f,
                static_cast<float>(size.x) / size.y, 0.1f, 3600.0f);
            const auto shifted = dsim::ApplyTemporalJitter(projection, jitter, size.x, size.y);
            for (float depth : {1.0f, 10.0f, 1000.0f}) {
                const auto point = XMVectorSet(0.1f, -0.2f, depth, 1);
                const auto original = XMVector3TransformCoord(point, projection);
                const auto moved = XMVector3TransformCoord(point, shifted);
                if (!Near((XMVectorGetX(moved)-XMVectorGetX(original)) * size.x * 0.5f, jitter.x, 0.0001f) ||
                    !Near((XMVectorGetY(original)-XMVectorGetY(moved)) * size.y * 0.5f, jitter.y, 0.0001f) ||
                    !Near(XMVectorGetZ(original), XMVectorGetZ(moved))) {
                    std::printf("Unexpected jitter at frame %llu, depth %.1f\n",
                                static_cast<unsigned long long>(frame), depth);
                    return 1;
                }
                const auto restored = XMVector3TransformCoord(moved, XMMatrixInverse(nullptr, shifted));
                if (!Near(XMVectorGetX(restored), 0.1f, 0.01f) ||
                    !Near(XMVectorGetY(restored), -0.2f, 0.01f) ||
                    !Near(XMVectorGetZ(restored), depth, depth * 0.002f)) return 1;
            }
        }
    }
    const auto identity = XMMatrixIdentity();
    const auto zeroSize = dsim::ApplyTemporalJitter(identity, {0.25f, 0.25f}, 0, 720);
    if (!XMMatrixIsIdentity(zeroSize)) return 1;
    // Неподвижная точка: из текущего clip через мир получаем clip
    // предыдущей камеры, даже когда камера переместилась и повернулась.
    const auto projection = XMMatrixPerspectiveFovLH(1.0f, 16.0f/9.0f, 1.0f, 3600.0f);
    const auto previousView = XMMatrixLookAtLH(XMVectorSet(0, 2, 0, 1),
        XMVectorSet(0, 2, 10, 1), XMVectorSet(0, 1, 0, 0));
    const auto currentView = XMMatrixLookAtLH(XMVectorSet(1, 2, 0, 1),
        XMVectorSet(2, 2, 10, 1), XMVectorSet(0, 1, 0, 0));
    const auto previousVP = previousView * projection;
    const auto currentVP = currentView * projection;
    const auto currentToPrevious = XMMatrixInverse(nullptr, currentVP) * previousVP;
    for (float distance : {5.0f, 20.0f, 200.0f}) {
        const auto world = XMVectorSet(0.5f, 1.5f, distance, 1);
        const auto currentClip = XMVector3TransformCoord(world, currentVP);
        const auto reprojected = XMVector3TransformCoord(currentClip, currentToPrevious);
        const auto expected = XMVector3TransformCoord(world, previousVP);
        if (!XMVector4NearEqual(reprojected, expected, XMVectorReplicate(0.0001f))) {
            std::printf("Camera reprojection failed at distance %.1f\n", distance);
            return 1;
        }
    }
    return 0;
}
