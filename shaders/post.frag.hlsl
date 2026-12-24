// Финальный проход: HDR-яркость -> отображаемый цвет.
#include "mesh.hlsli"

Texture2D<float4> hdrScene : register(t2);
Texture2D<float4> bloomTexture : register(t3);
SamplerState postSampler : register(s2);

float3 AcesFitted(float3 x)
{
    // Быстрая аппроксимация кривой ACES Filmic (Krzysztof Narkowicz, 2016).
    // Это не полный цветовой конвейер стандарта ACES.
    return saturate((x * (2.51f * x + 0.03f)) /
                    (x * (2.43f * x + 0.59f) + 0.14f));
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    const float4 scene = hdrScene.Load(int3(uint2(position.xy), 0));
    // F2 показывает компоненты нормали напрямую, без преобразования цвета.
    if (debugMode > 0.5f) {
        return scene;
    }
    // Свечение добавляется в линейном пространстве до тонмаппинга.
    const float3 bloom = bloomEnabled > 0.5f ? bloomTexture.SampleLevel(postSampler, uv, 0).rgb : 0.0f;
    const float3 radiance = max(scene.rgb + bloom * 0.25f, 0.0f);
    const float3 mapped = useAces > 0.5f
        ? AcesFitted(radiance)
        : saturate(radiance / (1.0f + radiance));
    const float3 srgb = (mapped <= 0.0031308f)
        ? 12.92f * mapped
        : 1.055f * pow(mapped, 1.0f / 2.4f) - 0.055f;
    return float4(srgb, scene.a);
}
