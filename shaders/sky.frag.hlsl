// Приближённое безоблачное небо с угловыми зависимостями Рэлея и Ми.
#include "mesh.hlsli"
#include "sky.hlsli"

float3 ToDisplay(float3 linearColor)
{
    // Как и у объектов сцены: Reinhard и кодирование в sRGB.
    const float3 radiance = max(linearColor, 0.0f);
    const float3 mapped = saturate(radiance / (1.0f + radiance));
    return (mapped <= 0.0031308f)
        ? 12.92f * mapped
        : 1.055f * pow(mapped, 1.0f / 2.4f) - 0.055f;
}

// Плавный value noise: случайное значение в узлах сетки интерполируется
// между ними. Несколько масштабов дают облакам крупную форму и мелкие края.
float Hash(float2 cell)
{
    return frac(sin(dot(cell, float2(127.1f, 311.7f))) * 43758.5453f);
}

float CloudNoise(float2 samplePosition)
{
    const float2 cell = floor(samplePosition);
    const float2 f = frac(samplePosition);
    const float2 blend = f * f * (3.0f - 2.0f * f);
    const float a = lerp(Hash(cell), Hash(cell + float2(1.0f, 0.0f)), blend.x);
    const float b = lerp(Hash(cell + float2(0.0f, 1.0f)), Hash(cell + 1.0f), blend.x);
    return lerp(a, b, blend.y);
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    // UV -> clip на дальней плоскости -> мировая точка на луче.
    const float4 clip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 1.0f, 1.0f);
    const float4 world = mul(clip, invViewProj);
    const float3 direction = normalize(world.xyz / world.w - cameraPosition);

    const float3 sky = SkyRadiance(direction, daylight, toSun);

    // Угловой радиус диска около 0,27°; smoothstep сглаживает край.
    const float alignment = dot(direction, toSun);
    const float sunDisk = smoothstep(0.999985f, 0.99999f, alignment);
    // Широкое, слабое свечение — художественная приближённая дымка.
    const float glow = pow(saturate(alignment), 128.0f) * 0.22f;
    const float3 sun = sunColor * sunIntensity * (sunDisk * 12.0f + glow);
    float3 color = sky + sun;

    if (cloudsEnabled > 0.5f && direction.y > 0.0f) {
        // Проекция на условную плоскость над зрителем. Добавка в знаменателе
        // предотвращает бесконечные координаты и мерцание около горизонта.
        const float2 samplePosition = direction.xz / (direction.y + 0.25f) * 2.5f;
        const float noise = 0.60f * CloudNoise(samplePosition) +
                            0.30f * CloudNoise(samplePosition * 2.0f) +
                            0.10f * CloudNoise(samplePosition * 4.0f);
        // Низкие облака постепенно исчезают у горизонта.
        const float opacity = smoothstep(0.48f, 0.66f, noise) *
                              smoothstep(0.02f, 0.20f, direction.y) * 0.85f;
        const float3 litCloud = lerp(float3(1.1f, 0.48f, 0.30f), float3(1.0f, 1.05f, 1.10f),
                                     smoothstep(0, 0.3f, toSun.y));
        const float3 cloudColor = lerp(float3(0.025f, 0.035f, 0.055f), litCloud, daylight);
        // Плотные облака частично закрывают диск солнца.
        color = lerp(color, cloudColor, opacity);
    }
    // В F2 постпроцесс выводит компоненты нормалей напрямую; кодируем небо
    // здесь, чтобы диагностический фон сохранил обычный вид.
    if (rain > 0) {
        const float3 overcast = lerp(float3(0.021f, 0.027f, 0.045f), float3(0.34f, 0.40f, 0.47f), daylight);
        color = lerp(color, overcast, 0.78f);
    }
    return float4(debugMode > 0.5f ? ToDisplay(color) : color, 1.0f);
}
