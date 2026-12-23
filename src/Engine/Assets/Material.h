#pragma once

#include <DirectXMath.h>

namespace dsim {
namespace gfx { class Texture; }

// Материал описывает внешний вид, а не геометрию.
// Текстура не принадлежит материалу: владелец должен пережить все материалы.
// specularStrength — сила белого блика, shininess — его резкость.
struct Material
{
    // Умеренный белый блик по умолчанию; больше exponent — уже блик.
    Material(const gfx::Texture& texture, const DirectX::XMFLOAT4& color,
             float strength = 0.35f, float exponent = 32.0f)
        : albedoTexture(&texture), baseColor(color),
          specularStrength(strength), shininess(exponent) {}

    const gfx::Texture* albedoTexture;
    DirectX::XMFLOAT4 baseColor;
    float specularStrength;
    float shininess;
};

} // namespace dsim
