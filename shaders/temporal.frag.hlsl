Texture2D<float4> currentFrame : register(t2);
Texture2D<float4> historyFrame : register(t3);
Texture2D<float> currentDepth : register(t5);
Texture2D<float> historyDepth : register(t8);
Texture2D<float> reactiveMask : register(t9);
Texture2D<float2> velocity : register(t10);
SamplerState linearClamp : register(s2);

cbuffer TemporalConstants : register(b2)
{
    row_major float4x4 currentToPrevious;
    float4 inverseW;
    float2 currentOffset;
    float historyWeight;
    float debugMask;
};

struct TemporalOutput
{
    float4 color : SV_Target0;
    float depth : SV_Target1;
};

float3 ToYCoCg(float3 c)
{
    return float3(dot(c, float3(0.25, 0.5, 0.25)), (c.r - c.b) * 0.5,
                  c.g * 0.5 - (c.r + c.b) * 0.25);
}

float3 FromYCoCg(float3 c)
{
    return float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
}

float3 CatmullRom5(float2 uv, float2 size)
{
    const float2 p = uv * size;
    const float2 base = floor(p - 0.5) + 0.5;
    const float2 f = p - base;
    const float2 w0 = -0.5 * f * (1 - f) * (1 - f);
    const float2 w3 = -0.5 * f * f * (1 - f);
    const float2 w2 = f * (0.5 + f * (2 - 1.5 * f));
    // Объединяем два средних веса билинейной выборкой, углы отбрасываем.
    const float2 mid = 1 - w0 - w3;
    const float2 center = (base + w2 / mid) / size;
    const float2 a = (base - 1) / size, b = (base + 2) / size;
    const float3 row = historyFrame.SampleLevel(linearClamp, center, 0).rgb * mid.x
        + historyFrame.SampleLevel(linearClamp, float2(a.x, center.y), 0).rgb * w0.x
        + historyFrame.SampleLevel(linearClamp, float2(b.x, center.y), 0).rgb * w3.x;
    const float3 sides = historyFrame.SampleLevel(linearClamp, float2(center.x, a.y), 0).rgb * w0.y
        + historyFrame.SampleLevel(linearClamp, float2(center.x, b.y), 0).rgb * w3.y;
    return (row * mid.y + sides * mid.x) / (mid.y + (w0.y + w3.y) * mid.x);
}

TemporalOutput main(float4 position : SV_Position, float2 uv : TEXCOORD0)
{
    const float2 currentUv = uv + currentOffset;
    uint width, height;
    currentFrame.GetDimensions(width, height);
    const int2 currentPixel = clamp(int2(currentUv * float2(width, height)),
                                    int2(0, 0), int2(width - 1, height - 1));
    const float depth = currentDepth.Load(int3(currentPixel, 0));
    const float4 current = currentFrame.Load(int3(currentPixel, 0));
    const float4 clip = float4(uv * float2(2, -2) + float2(-1, 1), depth, 1);
    const float linearDepth = rcp(max(dot(clip, inverseW), 1e-7));
    const bool reactive = reactiveMask.Load(int3(currentPixel, 0)) > 0.5f;
    TemporalOutput result;
    result.color = current;
    // Знак отличает подвижную поверхность от открывшегося за ней фона.
    result.depth = depth >= 1 ? 0 : (reactive ? -linearDepth : linearDepth);
    if (debugMask > 0.5f) {
        result.color = float4(reactive ? float3(1, 0, 0) : float3(0, 0, 0), 1);
        return result;
    }
    if (historyWeight == 0 || depth >= 1.0f || any(currentUv < 0) || any(currentUv > 1)) return result;
    // До смешивания любой выход оставляет вес истории строго нулевым.
    const float2 previousUv = uv - velocity.Load(int3(currentPixel, 0));
    if (any(previousUv < 0) || any(previousUv >= 1)) return result;
    const float4 previous = mul(clip, currentToPrevious);
    if (previous.w <= 0) return result;
    if (previous.z < 0 || previous.z > previous.w) return result;
    const int2 previousPixel = int2(previousUv * float2(width, height));
    const float oldDepth = historyDepth.Load(int3(previousPixel, 0));
    // Сравниваем в метрах в системе прошлой камеры, учитывая её перемещение.
    const float expected = previous.w * linearDepth;
    if (oldDepth == 0 || (oldDepth < 0) != reactive ||
        abs(abs(oldDepth) - expected) > max(0.05, 0.02 * expected)) return result;
    float3 sum = 0, squares = 0;
    float3 lo = ToYCoCg(current.rgb), hi = lo;
    [unroll] for (int y = -1; y <= 1; ++y) {
        [unroll] for (int x = -1; x <= 1; ++x) {
            const int2 q = clamp(currentPixel + int2(x, y), int2(0, 0), int2(width - 1, height - 1));
            const float3 sampleColor = ToYCoCg(currentFrame.Load(int3(q, 0)).rgb);
            sum += sampleColor;
            squares += sampleColor * sampleColor;
            lo = min(lo, sampleColor);
            hi = max(hi, sampleColor);
        }
    }
    const float3 mean = sum / 9;
    const float3 radius = 1.25 * sqrt(max(squares / 9 - mean * mean, 0));
    lo = max(lo, mean - radius);
    hi = min(hi, mean + radius);
    const float3 center = (lo + hi) * 0.5;
    const float3 delta = ToYCoCg(CatmullRom5(previousUv, float2(width, height))) - center;
    const float3 distance = abs(delta) / max((hi - lo) * 0.5, 1e-5);
    const float scale = max(1, max(distance.x, max(distance.y, distance.z)));
    const float3 history = max(FromYCoCg(center + delta / scale), 0);
    const float weight = reactive ? min(historyWeight, 0.65) : historyWeight;
    result.color = float4(lerp(current.rgb, history, weight), current.a);
    return result;
}
