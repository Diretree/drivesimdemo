Texture2D<float4> currentFrame : register(t2);
Texture2D<float4> historyFrame : register(t3);
SamplerState linearClamp : register(s2);

cbuffer TemporalConstants : register(b2)
{
    float2 currentOffset;
    float historyWeight;
    float padding;
};

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    const float2 currentUv = uv + currentOffset;
    const float4 current = currentFrame.SampleLevel(linearClamp, currentUv, 0);
    if (historyWeight == 0) return current;
    if (any(currentUv < 0) || any(currentUv > 1)) return current;
    // Сдерживаем шлейфы: история не выходит за диапазон текущих соседей.
    uint width, height;
    currentFrame.GetDimensions(width, height);
    const float2 texel = 1.0f / float2(width, height);
    float3 lo = current.rgb, hi = current.rgb;
    [unroll] for (int y = -1; y <= 1; ++y) {
        [unroll] for (int x = -1; x <= 1; ++x) {
            const float3 sampleColor = currentFrame.SampleLevel(
                linearClamp, currentUv + float2(x, y) * texel, 0).rgb;
            lo = min(lo, sampleColor);
            hi = max(hi, sampleColor);
        }
    }
    // История всегда читается в центре того же пикселя — без повторного размытия.
    const float3 history = clamp(historyFrame.Load(int3(int2(position.xy), 0)).rgb, lo, hi);
    return float4(lerp(current.rgb, history, historyWeight), current.a);
}
