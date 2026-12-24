// Уменьшаем HDR-кадр вдвое и оставляем только свет ярче порога.
Texture2D<float4> hdrScene : register(t2);
SamplerState postSampler : register(s2);

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    const float3 color = max(hdrScene.SampleLevel(postSampler, uv, 0).rgb, 0.0f);
    // Порог 1 — граница обычного диапазона яркости, до тонмаппинга.
    const float brightness = max(color.r, max(color.g, color.b));
    const float amount = max(brightness - 1.0f, 0.0f) / max(brightness, 1e-5f);
    return float4(color * amount, 1.0f);
}
