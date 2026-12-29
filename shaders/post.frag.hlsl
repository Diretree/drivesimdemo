// Финальный проход: HDR-яркость -> отображаемый цвет.
#include "mesh.hlsli"
#include "sky.hlsli"

Texture2D<float4> hdrScene : register(t2);
Texture2D<float4> bloomTexture : register(t3);
Buffer<float> exposure : register(t30);
SamplerState postSampler : register(s2);
Texture2D<float> ssaoTexture : register(t6);
Texture2D<float4> ambientTexture : register(t7);
Texture2D<float4> normalBuffer : register(t4);
Texture2D<float> depthBuffer : register(t5);

float3 AcesFitted(float3 x)
{
    // Быстрая аппроксимация кривой ACES Filmic (Krzysztof Narkowicz, 2016).
    // Это не полный цветовой конвейер стандарта ACES.
    return saturate((x * (2.51f * x + 0.03f)) /
                    (x * (2.43f * x + 0.59f) + 0.14f));
}

float3 ToDisplay(float3 sceneColor, float2 uv)
{
    // Свечение добавляется в линейном пространстве до тонмаппинга.
    const float3 bloom = bloomEnabled > 0.5f ? bloomTexture.SampleLevel(postSampler, uv, 0).rgb : 0.0f;
    // Вычитаем только перекрытую долю фонового света; солнце остаётся прежним.
    const float ao = ssaoEnabled > 0.5f ? ssaoTexture.SampleLevel(postSampler, uv, 0) : 1.0f;
    const float3 ambient = ssaoEnabled > 0.5f ? ambientTexture.SampleLevel(postSampler, uv, 0).rgb : 0.0f;
    const float contact = ao * lerp(.74f,1,ao);
    const float3 radiance = max(sceneColor - ambient * (1.0f - contact) + bloom * bloomStrength, 0.0f) * exposure[0];
    float3 mapped = radiance / (1.0f + radiance);
    if (useAces > 0.5f) {
        // Мягкое плечо до насыщения ACES, общий множитель сохраняет оттенок.
        float peak = max(radiance.r,max(radiance.g,radiance.b));
        float excess = max(0,peak-1.6f);
        const float3 film = AcesFitted(radiance * (1-excess/(peak+1e-5f)*excess/(excess+5)));
        const float luma = dot(film, float3(0.2126f, 0.7152f, 0.0722f));
        const float3 graded = lerp(luma.xxx, film, 0.93f);
        mapped = saturate(lerp(mapped, graded, lerp(0.35f, 0.86f, daylight)));
    }
    return (mapped <= 0.0031308f)
        ? 12.92f * mapped
        : 1.055f * pow(max(mapped, 0.0f), 1.0f / 2.4f) - 0.055f;
}

float3 SampleDisplay(float2 uv)
{
    // В MVP соседние пробы HDR-пространства тоже преобразуем для поиска краёв.
    return ToDisplay(hdrScene.SampleLevel(postSampler, uv, 0).rgb, uv);
}

float Luma(float3 color)
{
    // Приближённая яркость экранного цвета: зелёный влияет сильнее синего.
    return dot(color, float3(0.299f, 0.587f, 0.114f));
}

float3 ApplyFxaa(float2 uv, float3 center)
{
    uint width, height;
    hdrScene.GetDimensions(width, height);
    const float2 texel = 1.0f / float2(width, height);
    const float3 nw = SampleDisplay(uv + texel * float2(-1.0f, -1.0f));
    const float3 ne = SampleDisplay(uv + texel * float2( 1.0f, -1.0f));
    const float3 sw = SampleDisplay(uv + texel * float2(-1.0f,  1.0f));
    const float3 se = SampleDisplay(uv + texel * float2( 1.0f,  1.0f));
    const float lumaCenter = Luma(center);
    const float lumaNw = Luma(nw);
    const float lumaNe = Luma(ne);
    const float lumaSw = Luma(sw);
    const float lumaSe = Luma(se);
    const float lumaMin = min(lumaCenter, min(min(lumaNw, lumaNe), min(lumaSw, lumaSe)));
    const float lumaMax = max(lumaCenter, max(max(lumaNw, lumaNe), max(lumaSw, lumaSe)));

    // Малый перепад — не край: сохраняем исходный пиксель без размытия.
    if (lumaMax - lumaMin < max(0.0312f, lumaMax * 0.125f)) {
        return center;
    }

    // Направление вдоль предполагаемого края по разности яркостей диагоналей.
    float2 direction;
    direction.x = -((lumaNw + lumaNe) - (lumaSw + lumaSe));
    direction.y = (lumaNw + lumaSw) - (lumaNe + lumaSe);
    const float reduce = max((lumaNw + lumaNe + lumaSw + lumaSe) * (0.25f / 8.0f),
                             1.0f / 128.0f);
    direction = clamp(direction / (min(abs(direction.x), abs(direction.y)) + reduce),
                      -8.0f, 8.0f) * texel;

    const float3 inner = 0.5f * (SampleDisplay(uv - direction / 6.0f) +
                                  SampleDisplay(uv + direction / 6.0f));
    const float3 wider = 0.5f * inner + 0.25f * (SampleDisplay(uv - direction * 0.5f) +
                                                  SampleDisplay(uv + direction * 0.5f));
    const float lumaWider = Luma(wider);
    // Если широкая выборка выходит за яркости исходного края, берём узкую.
    return (lumaWider < lumaMin || lumaWider > lumaMax) ? inner : wider;
}

// SSR: в перспективной проекции 1/w после обратного преобразования даёт
// расстояние вдоль оси камеры. Сравниваем глубины в метрах, а не в шкале D24.
float3 WetReflection(int2 pixel, float2 uv, float3 base)
{
    const float4 surface = normalBuffer.Load(int3(pixel, 0));
    if (surface.a <= 1) return base;
    const float depth = depthBuffer.Load(int3(pixel, 0));
    const float4 world = mul(float4(uv * float2(2, -2) + float2(-1, 1), depth, 1), invViewProj);
    const float3 start = world.xyz / world.w;
    const float3 incident = normalize(start - cameraPosition);
    const float3 ray = reflect(incident, normalize(surface.xyz));
    const float3 sky = GlossySky(ray, 0.16f);
    float3 reflected = sky;
    uint width, height;
    depthBuffer.GetDimensions(width, height);
    // Уплотняем пробы у машины и уточняем первое пересечение делением пополам.
    float lo = 0.04f;
    float hi = 0;
    float2 hit = 0;
    float gap = 0;
    [loop]
    for (int i = 1; i <= 32; ++i) {
        const float distance = hi > 0 ? (lo + hi) * 0.5f : 0.12f * i + 0.055f * i * i;
        const float4 probe = mul(float4(start + distance * ray, 1), viewProj);
        if (probe.w <= 0) break;
        const float2 ndc = probe.xy / probe.w;
        if (any(abs(ndc) >= 1)) break;
        const float2 sampleUv = ndc * float2(0.5f, -0.5f) + 0.5f;
        const float z = depthBuffer.Load(int3(sampleUv * float2(width, height), 0));
        const float sceneDepth = rcp(mul(float4(ndc, z, 1), invViewProj).w);
        if (probe.w > sceneDepth && z < 1) {
            hi = distance;
            hit = sampleUv;
            gap = probe.w - sceneDepth;
        } else {
            lo = distance;
        }
        if (hi > 0 && hi - lo < 0.06f) break;
    }
    if (hi > 0) {
        const float2 border = min(hit, 1 - hit);
        const float confidence = smoothstep(0, 0.06f, min(border.x, border.y))
                               * (1 - smoothstep(0.25f, 1.2f, gap)) * (1 - smoothstep(10, 32, hi));
        reflected = lerp(sky, hdrScene.SampleLevel(postSampler, hit, 0).rgb, confidence);
    }
    // При скользящем взгляде вода сильнее отражает свет (Френель).
    const float weight = (surface.a - 1) * (0.12f + 0.52f * pow(saturate(1 + incident.y), 5));
    return lerp(base, reflected, weight);
}

// CAS в HDR: ограничиваем усиление по локальному контрасту до тонмаппинга.
float3 ApplyCas(float2 uv, float3 c)
{
    uint width, height;
    hdrScene.GetDimensions(width, height);
    const float2 dx = float2(1.0 / width, 0), dy = float2(0, 1.0 / height);
    const float3 n = hdrScene.SampleLevel(postSampler, uv - dy, 0).rgb;
    const float3 s = hdrScene.SampleLevel(postSampler, uv + dy, 0).rgb;
    const float3 e = hdrScene.SampleLevel(postSampler, uv + dx, 0).rgb;
    const float3 w = hdrScene.SampleLevel(postSampler, uv - dx, 0).rgb;
    const float3 lo = min(c, min(min(n, s), min(e, w)));
    const float3 hi = max(c, max(max(n, s), max(e, w)));
    const float weight = -0.10 * sqrt(saturate(Luma(lo) / max(Luma(hi), 1e-5)));
    return clamp((c + weight * (n + s + e + w)) / (1 + 4 * weight), lo, hi);
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    const float4 scene = hdrScene.Load(int3(uint2(position.xy), 0));
    // F2 показывает компоненты нормали напрямую, без преобразования и FXAA.
    if (debugMode > 0.5f) {
        return scene;
    }
    const float3 resolved = aaMode == 2 ? ApplyCas(uv, scene.rgb) : scene.rgb;
    const float3 color = ToDisplay(resolved, uv);
    float3 result = aaMode == 1 ? ApplyFxaa(uv, color) : color;
    // Один луч на пиксель лужи. Пробы соседей FXAA повторно его не запускают.
    if (wetRoad > 0) {
        const float3 reflected = WetReflection(int2(position.xy), uv, resolved);
        result += ToDisplay(reflected, uv) - color;
    }
    return float4(result, scene.a);
}
