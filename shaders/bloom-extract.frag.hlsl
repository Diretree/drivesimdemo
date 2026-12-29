// Уменьшаем HDR-кадр вдвое и оставляем только свет ярче порога.
#include "mesh.hlsli"
Buffer<float> exposure : register(t30);
Texture2D<float4> hdrScene : register(t2);
SamplerState postSampler : register(s2);

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    const float3 color = max(hdrScene.SampleLevel(postSampler, uv, 0).rgb, 0.0f);
    // Порог после экспозиции, размытие остаётся в единицах сцены.
    const float brightness = max(color.r, max(color.g, color.b)) * exposure[0];
    const float amount = max(brightness - bloomThreshold, 0.0f) / max(brightness, 1e-5f);
    return float4(color * amount, 1.0f);
}
