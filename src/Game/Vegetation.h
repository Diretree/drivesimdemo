#pragma once

#include <Engine/Assets/Mesh.h>

namespace game {
// Основная крона сохраняет силуэт, дополнительная листва видна вблизи.
enum class Species { kPoplar, kBirch };
void BuildTree(dsim::Mesh& wood, dsim::Mesh& crown, dsim::Mesh& detail, Species species);
void BuildShrub(dsim::Mesh& mesh);
void BuildGrass(dsim::Mesh& mesh);

// Срезанный угол между аллеей и подходом к переходу, оценочное положение.
inline constexpr DirectX::XMFLOAT2 kTrailStart {68, -21.55f}, kTrailEnd {93, -12.4f};
}
