// Финальный проход: HDR-яркость -> отображаемый цвет.
#include "mesh.hlsli"

Texture2D<float4> hdrScene : register(t2);
Texture2D<float4> bloomTexture : register(t3);
SamplerState postSampler : register(s2);
Texture2D<float> ssaoTexture : register(t6);
Texture2D<float4> ambientTexture : register(t7);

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
    const float3 radiance = max(sceneColor - ambient * (1.0f - ao) + bloom * 0.25f, 0.0f);
    const float3 mapped = useAces > 0.5f
        ? AcesFitted(radiance)
        : saturate(radiance / (1.0f + radiance));
    return (mapped <= 0.0031308f)
        ? 12.92f * mapped
        : 1.055f * pow(mapped, 1.0f / 2.4f) - 0.055f;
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

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    const float4 scene = hdrScene.Load(int3(uint2(position.xy), 0));
    // F2 показывает компоненты нормали напрямую, без преобразования и FXAA.
    if (debugMode > 0.5f) {
        return scene;
    }
    const float3 color = ToDisplay(scene.rgb, uv);
    return float4(fxaaEnabled > 0.5f ? ApplyFxaa(uv, color) : color, scene.a);
}
