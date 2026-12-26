#pragma once

#include <DirectXMath.h>

#include <array>
#include <cstddef>

namespace dsim {

// Каждый следующий каскад покрывает втрое большую глубину камеры.
// Ближний охватывает исходную группу объектов, дальний — тестовую площадку.
inline constexpr std::array kCascadeEnds = { 12.0f, 36.0f, 108.0f };
// Первая зона покрывает улицу, вторая — соседние дома, третья — обзор квартала.
inline constexpr std::array kCityCascadeEnds = { 45.0f, 220.0f, 1250.0f };
inline constexpr std::size_t kCascadeCount = kCascadeEnds.size();
inline constexpr unsigned int kShadowSize = 2048; // 16 МиБ на слой D32
using ShadowMatrices = std::array<DirectX::XMMATRIX, kCascadeCount>;

// Для симметричной перспективной камеры. toSun — единичный вектор в мире.
//
// casterMargin — продление теневого объёма в сторону солнца, метры: насколько
// за границей видимого объёма могут находиться кастеры (объекты, бросающие
// тень) и всё ещё отбрасывать тень внутрь объёма. Вдоль луча расстояние
// от верхушки до земли равно высоте здания, делённой на toSun.y.
[[nodiscard]] ShadowMatrices BuildShadowMatrices(const DirectX::XMMATRIX& view,
                                                 const DirectX::XMMATRIX& projection,
                                                 const DirectX::XMFLOAT3& toSun,
                                                 float casterMargin = 24.0f,
                                                 const std::array<float, kCascadeCount>& ends = kCascadeEnds);

} // namespace dsim
