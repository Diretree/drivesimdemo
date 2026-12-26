#include "mesh.hlsli"

Texture2D<float> depthBuffer : register(t5);

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0, float opacity : TEXCOORD1) : SV_Target
{
    // После постобработки DSV отвязан, проверяем видимость по глубине сцены.
    clip(depthBuffer.Load(int3(position.xy, 0)) - position.z);
    const float2 edge = 1 - abs(2 * uv - 1);
    return float4(float3(0.75f, 0.85f, 0.96f) * (0.55f + 0.45f * daylight),
                  opacity * edge.x * edge.y);
}
