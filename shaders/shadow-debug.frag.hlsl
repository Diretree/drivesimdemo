#include "mesh.hlsli"

Texture2DArray<float> shadowMap : register(t1);

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    uint width, height, layers;
    shadowMap.GetDimensions(width, height, layers);
    // Слева направо — ближняя, средняя и дальняя карты.
    const float column = saturate(uv.x) * layers;
    const uint layer = min(uint(column), layers - 1);
    const float2 localUv = float2(column - layer, saturate(uv.y));
    const uint2 pixel = min(uint2(localUv * float2(width, height)), uint2(width - 1, height - 1));
    const float depth = shadowMap.Load(int4(pixel, layer, 0));
    return float4(depth.xxx, 1.0f);
}
