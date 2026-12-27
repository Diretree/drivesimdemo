#pragma once

#include <Engine/Assets/Mesh.h>

namespace game {
// Основная крона сохраняет силуэт, дополнительная листва видна вблизи.
enum class Species { kPoplar, kBirch };
void BuildTree(dsim::Mesh& wood, dsim::Mesh& forks, dsim::Mesh& crown, dsim::Mesh& detail,
               Species species);
void BuildShrub(dsim::Mesh& mesh);
void BuildGrass(dsim::Mesh& base, dsim::Mesh& detail);
inline constexpr float kFineGrassRange = 19.f;

// Срезанный угол между аллеей и подходом к переходу, оценочное положение.
inline constexpr DirectX::XMFLOAT2 kTrailStart {68, -21.55f}, kTrailEnd {93, -12.4f};
}
