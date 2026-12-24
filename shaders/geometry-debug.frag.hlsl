// Слева — нормали из буфера, справа — глубина, восстановленная в метрах.
#include "mesh.hlsli"

Texture2D<float4> normalBuffer : register(t4);
Texture2D<float> depthBuffer : register(t5);

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    uint width, height;
    normalBuffer.GetDimensions(width, height);
    // Каждое изображение масштабируется на половину ширины экрана.
    const float2 sourceUv = float2(frac(uv.x * 2.0f), uv.y);
    const int2 pixel = int2(min(uint2(sourceUv * float2(width, height)), uint2(width - 1, height - 1)));
    const float4 normal = normalBuffer.Load(int3(pixel, 0));
    if (normal.a < 0.5f) {
        return float4(0.0f, 0.0f, 0.0f, 1.0f);
    }
    if (uv.x < 0.5f) {
        return float4(normal.xyz * 0.5f + 0.5f, 1.0f);
    }
    const float depth = depthBuffer.Load(int3(pixel, 0));
    const float4 clip = float4(sourceUv.x * 2.0f - 1.0f, 1.0f - sourceUv.y * 2.0f, depth, 1.0f);
    const float4 world = mul(clip, invViewProj);
    const float viewDepth = mul(float4(world.xyz / world.w, 1.0f), viewProj).w;
    // Близкие точки светлые; после 100 единиц сцены — чёрные.
    const float shade = 1.0f - saturate(viewDepth / 100.0f);
    return float4(shade.xxx, 1.0f);
}
