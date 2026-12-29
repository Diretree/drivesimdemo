#pragma once

#include <DirectXMath.h>

#include <array>
#include <cstddef>

namespace dsim {

inline constexpr std::size_t kCascadeCount = 4;
inline constexpr float kDemoShadowRange = 108.0f;
inline constexpr float kCityShadowRange = 1250.0f;
inline constexpr unsigned int kShadowSize = 2048; // 16 МиБ на слой D32
using ShadowMatrices = std::array<DirectX::XMMATRIX, kCascadeCount>;
struct CascadeLayout
{
    std::array<float, kCascadeCount> ends;
    std::array<float, kCascadeCount> blendStarts;
    std::array<float, kCascadeCount> worldTexels;
};

// Для симметричной перспективной камеры. toSun — единичный вектор в мире.
//
// casterMargin — продление теневого объёма в сторону солнца, метры: насколько
// за границей видимого объёма могут находиться кастеры (объекты, бросающие
// тень) и всё ещё отбрасывать тень внутрь объёма. Вдоль луча расстояние
// от верхушки до земли равно высоте здания, делённой на toSun.y.
[[nodiscard]] ShadowMatrices BuildShadowMatrices(const DirectX::XMMATRIX& view,
                                                 const DirectX::XMMATRIX& projection,
                                                 const DirectX::XMFLOAT3& toSun,
                                                 float casterMargin, float range,
                                                 CascadeLayout& layout);

} // namespace dsim
