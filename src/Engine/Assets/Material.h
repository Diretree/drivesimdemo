#pragma once

#include <DirectXMath.h>

namespace dsim {
namespace gfx { class Texture; }

// Те же коды в mesh.frag.hlsl. Для процедурных поверхностей текстура не нужна.
enum class Surface { kTexture, kSolid, kGrass, kPaving, kRoad, kFacade, kShop, kLamp, kLeaves,
                     kBrakeLight, kSign, kSkid, kAutoFinish, kPlate, kRunningLight,
                     kBrick, kTower, kBrickShop, kCrossingSign, kRoofSheet, kCondenser, kLoggia,
                     kBark, kSprig, kBirch, kBlade, kStreet, kSignal, kBarrier, kUtility, kDepartmentStore,
                     kRibbonGlass };

// Диапазон обоих параметров — [0, 1]. По умолчанию — полуматовый диэлектрик.
struct PbrParameters
{
    float metallic = 0.0f;  // 0 — диэлектрик, 1 — металл
    float roughness = 0.5f; // чем больше, тем шире блик
    float coat = 0.0f;      // вес прозрачного верхнего слоя из Blender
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
    Surface surface = Surface::kTexture;

    Material(Surface type, const DirectX::XMFLOAT4& color, float roughness = 0.85f)
        : albedoTexture(nullptr), baseColor(color), specularStrength(0.04f),
          shininess(16.0f), pbr{ 0.0f, roughness }, surface(type) {}
};

} // namespace dsim
