Texture2D<float4> currentFrame : register(t2);
Texture2D<float4> historyFrame : register(t3);
Texture2D<float> currentDepth : register(t5);
Texture2D<float> historyDepth : register(t8);
Texture2D<float> reactiveMask : register(t9);
SamplerState linearClamp : register(s2);

cbuffer TemporalConstants : register(b2)
{
    row_major float4x4 currentToPrevious;
    float2 currentOffset;
    float historyWeight;
    float debugMask;
};

struct TemporalOutput
{
    float4 color : SV_Target0;
    float depth : SV_Target1;
};

TemporalOutput main(float4 position : SV_Position, float2 uv : TEXCOORD0)
{
    const float2 currentUv = uv + currentOffset;
    const float4 current = currentFrame.SampleLevel(linearClamp, currentUv, 0);
    uint width, height;
    currentFrame.GetDimensions(width, height);
    const int2 currentPixel = clamp(int2(currentUv * float2(width, height)),
                                    int2(0, 0), int2(width - 1, height - 1));
    const float depth = currentDepth.Load(int3(currentPixel, 0));
    const bool reactive = reactiveMask.Load(int3(currentPixel, 0)) > 0.5f;
    TemporalOutput result;
    result.color = current;
    // Знак глубины также хранит маску предыдущего кадра без отдельной текстуры.
    result.depth = reactive ? -depth : depth;
    if (debugMask > 0.5f) {
        result.color = float4(reactive ? float3(1, 0, 0) : float3(0, 0, 0), 1);
        return result;
    }
    if (reactive || historyWeight == 0 || depth >= 1.0f || any(currentUv < 0) || any(currentUv > 1)) return result;
    const float4 clip = float4(uv * float2(2, -2) + float2(-1, 1), depth, 1);
    const float4 previous = mul(clip, currentToPrevious);
    if (previous.w <= 0) return result;
    const float3 previousNdc = previous.xyz / previous.w;
    const float2 previousUv = previousNdc.xy * float2(0.5f, -0.5f) + 0.5f;
    if (any(previousUv < 0) || any(previousUv >= 1) || previousNdc.z < 0 || previousNdc.z > 1) return result;
    const int2 previousPixel = int2(previousUv * float2(width, height));
    const float oldDepth = historyDepth.Load(int3(previousPixel, 0));
    // D24 нелинеен: порог экспериментальный и особенно груб на дальних объектах.
    if (oldDepth <= 0 || abs(oldDepth - previousNdc.z) > 0.0002f) return result;
    // Сдерживаем шлейфы: история не выходит за диапазон текущих соседей.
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
    // Ближайший пиксель не размывает историю повторной билинейной выборкой.
    const float3 history = clamp(historyFrame.Load(int3(previousPixel, 0)).rgb, lo, hi);
    result.color = float4(lerp(current.rgb, history, historyWeight), current.a);
    return result;
}
