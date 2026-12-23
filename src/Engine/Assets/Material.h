#pragma once

#include <DirectXMath.h>

namespace dsim {
namespace gfx { class Texture; }

// Диапазон обоих параметров — [0, 1]. По умолчанию — полуматовый диэлектрик.
struct PbrParameters
{
    float metallic = 0.0f;  // 0 — диэлектрик, 1 — металл
    float roughness = 0.5f; // чем больше, тем шире блик
};

// Материал описывает внешний вид, а не геометрию.
// Текстура не принадлежит материалу: владелец должен пережить все материалы.
// specularStrength — сила белого блика, shininess — его резкость.
struct Material
{
    // Умеренный белый блик по умолчанию; больше exponent — уже блик.
    Material(const gfx::Texture& texture, const DirectX::XMFLOAT4& color,
             float strength = 0.35f, float exponent = 32.0f,
             PbrParameters parameters = {})
        : albedoTexture(&texture), baseColor(color),
          specularStrength(strength), shininess(exponent), pbr(parameters) {}

    const gfx::Texture* albedoTexture;
    DirectX::XMFLOAT4 baseColor;
    float specularStrength;
    float shininess;
    PbrParameters pbr;
};

} // namespace dsim
