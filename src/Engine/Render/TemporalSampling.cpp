#include "TemporalSampling.h"

namespace dsim {
namespace {

float RadicalInverse(uint32_t value, uint32_t base)
{
    const float inverseBase = 1.0f / static_cast<float>(base);
    float factor = inverseBase;
    float result = 0;
    while (value > 0) {
        result += static_cast<float>(value % base) * factor;
        value /= base;
        factor *= inverseBase;
    }
    return result;
}

} // namespace

DirectX::XMFLOAT2 TemporalJitter(uint64_t frame)
{
    constexpr uint32_t kSequenceLength = 8;
    const uint32_t index = static_cast<uint32_t>(frame % kSequenceLength) + 1;
    return {RadicalInverse(index, 2) - 0.5f, RadicalInverse(index, 3) - 0.5f};
}

DirectX::XMMATRIX ApplyTemporalJitter(const DirectX::XMMATRIX& projection,
                                     DirectX::XMFLOAT2 pixelOffset,
                                     uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0) return projection;
    // В clip-space один пиксель равен 2 / размеру; ось Y экрана направлена вниз.
    const float x = 2.0f * pixelOffset.x / static_cast<float>(width);
    const float y = -2.0f * pixelOffset.y / static_cast<float>(height);
    return projection * DirectX::XMMatrixTranslation(x, y, 0);
}

} // namespace dsim
