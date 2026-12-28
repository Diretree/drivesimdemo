#pragma once

#include <DirectXMath.h>
#include <cstdint>

namespace dsim {

// Смещение в пикселях экрана: X вправо, Y вниз.
// Последовательность повторяется через восемь кадров.
[[nodiscard]] DirectX::XMFLOAT2 TemporalJitter(uint64_t frame);

// Перенос после проекции в однородных координатах не меняет глубину.
// Нулевой размер оставляет матрицу без изменения.
[[nodiscard]] DirectX::XMMATRIX ApplyTemporalJitter(const DirectX::XMMATRIX& projection,
                                                    DirectX::XMFLOAT2 pixelOffset,
                                                    uint32_t width, uint32_t height);

} // namespace dsim
