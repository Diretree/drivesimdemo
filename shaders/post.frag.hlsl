// Финальный проход: HDR-яркость -> отображаемый цвет.
#include "mesh.hlsli"

Texture2D<float4> hdrScene : register(t2);

float4 main(float4 position : SV_Position) : SV_Target
{
    const float4 scene = hdrScene.Load(int3(uint2(position.xy), 0));
    // F2 показывает компоненты нормали напрямую, без преобразования цвета.
    if (debugMode > 0.5f) {
        return scene;
    }
    const float3 radiance = max(scene.rgb, 0.0f);
    const float3 mapped = saturate(radiance / (1.0f + radiance));
    const float3 srgb = (mapped <= 0.0031308f)
        ? 12.92f * mapped
        : 1.055f * pow(mapped, 1.0f / 2.4f) - 0.055f;
    return float4(srgb, scene.a);
}
