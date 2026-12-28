Texture2D<float4> currentFrame : register(t2);
Texture2D<float4> historyFrame : register(t3);
SamplerState linearClamp : register(s2);

cbuffer TemporalConstants : register(b2)
{
    float2 historyOffset;
    float historyWeight;
    float padding;
};

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    const int2 pixel = int2(position.xy);
    const float4 current = currentFrame.Load(int3(pixel, 0));
    if (historyWeight == 0) return current;
    const float2 historyUv = uv + historyOffset;
    if (any(historyUv < 0) || any(historyUv > 1)) return current;
    // Сдерживаем шлейфы: история не выходит за диапазон текущих соседей.
    uint width, height;
    currentFrame.GetDimensions(width, height);
    float3 lo = current.rgb, hi = current.rgb;
    [unroll] for (int y = -1; y <= 1; ++y) {
        [unroll] for (int x = -1; x <= 1; ++x) {
            const int2 p = clamp(pixel + int2(x, y), int2(0, 0), int2(width - 1, height - 1));
            const float3 sampleColor = currentFrame.Load(int3(p, 0)).rgb;
            lo = min(lo, sampleColor);
            hi = max(hi, sampleColor);
        }
    }
    const float3 history = clamp(historyFrame.SampleLevel(linearClamp, historyUv, 0).rgb, lo, hi);
    return float4(lerp(current.rgb, history, historyWeight), current.a);
}
