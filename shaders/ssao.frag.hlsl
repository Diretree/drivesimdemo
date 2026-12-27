// Упрощённое экранное затенение на основе глубины и мировых нормалей.
#include "mesh.hlsli"

Texture2D<float4> normalBuffer : register(t4);
Texture2D<float> depthBuffer : register(t5);

float3 WorldPosition(float2 uv, float depth)
{
    const float4 clip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, depth, 1.0f);
    const float4 world = mul(clip, invViewProj);
    return world.xyz / world.w;
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    uint width, height;
    depthBuffer.GetDimensions(width, height);
    const int2 limit = int2(width - 1, height - 1);
    const int2 centerPixel = min(int2(uv * float2(width, height)), limit);
    const float4 surface = normalBuffer.Load(int3(centerPixel, 0));
    if (surface.a < 0.5f) {
        return 1.0f; // небо не затеняем
    }

    // UV именно центра выбранного текселя: depth и координаты должны совпадать.
    const float2 texel = 1.0f / float2(width, height);
    const float2 centerUv = (float2(centerPixel) + 0.5f) * texel;
    const float3 center = WorldPosition(centerUv, depthBuffer.Load(int3(centerPixel, 0)));
    const float3 normal = normalize(surface.xyz);

    // Восемь направлений и два радиуса на экране. Дистанция в мире ограничена,
    // чтобы далёкие объекты не затемняли поверхность перед камерой.
    const int2 offsets[8] = {
        int2(1, 0), int2(1, 1), int2(0, 1), int2(-1, 1),
        int2(-1, 0), int2(-1, -1), int2(0, -1), int2(1, -1)
    };
    const float viewDepth = mul(float4(center, 1.0f), viewProj).w;
    // Близкие поверхности занимают больше пикселей; ограничиваем радиус,
    // чтобы стоимость и артефакты на краях экрана оставались умеренными.
    const float screenRadius = clamp(float(height) * 0.38f / max(viewDepth, 0.1f), 3.0f, max(3.0f, 0.045f * height));
    float occlusion = 0.0f;
    [unroll]
    for (int ring = 1; ring <= 2; ++ring) {
        [unroll]
        for (int i = 0; i < 8; ++i) {
            // Внутреннее кольцо ловит контакт с землёй, внешнее — углы стен.
            const float radius = screenRadius * (ring == 1 ? 0.27f : 1.0f);
            const int2 samplePixel = centerPixel + int2(round(normalize(float2(offsets[i])) * radius));
            if (any(samplePixel < 0) || any(samplePixel > limit)) {
                continue;
            }
            if (normalBuffer.Load(int3(samplePixel, 0)).a < 0.5f) {
                continue;
            }
            const float2 sampleUv = (float2(samplePixel) + 0.5f) * texel;
            const float3 delta = WorldPosition(sampleUv, depthBuffer.Load(int3(samplePixel, 0))) - center;
            const float distanceToSample = length(delta);
            // Зазор 1 см и угловой порог подавляют шум на плоских поверхностях.
            if (distanceToSample > 0.01f && distanceToSample < 0.85f) {
                const float above = saturate((dot(normal, delta) - 0.01f) / distanceToSample - 0.09f);
                const float falloff = 1.0f - smoothstep(0.08f, 0.85f, distanceToSample);
                occlusion += above * falloff;
            }
        }
    }
    // 16 возможных проб; умеренная сила вместо широкой «второй тени».
    const float visibility = max(0.32f, 1.0f - occlusion * (2.6f / 16.0f));
    return float4(visibility.xxx, 1.0f);
}
