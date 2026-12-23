#pragma once

#include <DirectXMath.h>

#include <array>
#include <cstddef>

namespace dsim {

// Каждый следующий каскад покрывает втрое большую глубину камеры.
// Ближний охватывает исходную группу объектов, дальний — тестовую площадку.
inline constexpr std::array kCascadeEnds = { 12.0f, 36.0f, 108.0f };
inline constexpr std::size_t kCascadeCount = kCascadeEnds.size();
inline constexpr unsigned int kShadowSize = 2048; // 16 МиБ на слой D32
using ShadowMatrices = std::array<DirectX::XMMATRIX, kCascadeCount>;

// Для симметричной перспективной камеры. toSun — единичный вектор в мире.
[[nodiscard]] ShadowMatrices BuildShadowMatrices(const DirectX::XMMATRIX& view,
                                                 const DirectX::XMMATRIX& projection,
                                                 const DirectX::XMFLOAT3& toSun);

} // namespace dsim
