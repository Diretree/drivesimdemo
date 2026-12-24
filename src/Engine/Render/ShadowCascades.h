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
//
// casterMargin — продление теневого объёма в сторону солнца, метры: насколько
// за границей видимого объёма могут находиться кастеры (объекты, бросающие
// тень) и всё ещё отбрасывать тень внутрь объёма. Нужно не меньше
// горизонтальной тяги тени самого высокого объекта: h / tan(угол высоты
// солнца). Демо-сцене (кубы 2–4 м) хватает 24 м; городу (здания до 48 м,
// солнце ~54°) нужно ~96 м — иначе тени высоких зданий «появляются и
// исчезают» на границе объёма при движении камеры.
[[nodiscard]] ShadowMatrices BuildShadowMatrices(const DirectX::XMMATRIX& view,
                                                 const DirectX::XMMATRIX& projection,
                                                 const DirectX::XMFLOAT3& toSun,
                                                 float casterMargin = 24.0f);

} // namespace dsim
