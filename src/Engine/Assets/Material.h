#pragma once

#include <DirectXMath.h>

namespace dsim {
namespace gfx { class Texture; }

// Материал описывает внешний вид, а не геометрию.
// Текстура не принадлежит материалу: владелец должен пережить все материалы.
// Параметры блика Blinn–Phong будут добавлены отдельным шагом M3.
struct Material
{
    Material(const gfx::Texture& texture, const DirectX::XMFLOAT4& color)
        : albedoTexture(&texture), baseColor(color) {}

    const gfx::Texture* albedoTexture;
    DirectX::XMFLOAT4 baseColor;
};

} // namespace dsim
