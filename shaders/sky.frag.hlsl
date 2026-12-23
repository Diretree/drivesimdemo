// Приближённое безоблачное небо: художественный градиент, не физическая модель.
#include "mesh.hlsli"

float3 ToDisplay(float3 linearColor)
{
    // Как и у объектов сцены: Reinhard и кодирование в sRGB.
    const float3 radiance = max(linearColor, 0.0f);
    const float3 mapped = saturate(radiance / (1.0f + radiance));
    return (mapped <= 0.0031308f)
        ? 12.92f * mapped
        : 1.055f * pow(mapped, 1.0f / 2.4f) - 0.055f;
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    // UV -> clip на дальней плоскости -> мировая точка на луче.
    const float4 clip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 1.0f, 1.0f);
    const float4 world = mul(clip, invViewProj);
    const float3 direction = normalize(world.xyz / world.w - cameraPosition);

    // Цвета заданы в линейном пространстве: светлый горизонт и голубой зенит.
    const float3 horizon = float3(0.52f, 0.65f, 0.80f);
    const float3 zenith = float3(0.07f, 0.22f, 0.52f);
    const float elevation = saturate(direction.y);
    const float3 daySky = lerp(horizon, zenith, pow(elevation, 0.45f));
    const float3 nightSky = lerp(float3(0.025f, 0.035f, 0.065f),
                                 float3(0.004f, 0.009f, 0.025f), elevation);
    // Закатная полоса появляется около горизонта, когда солнце низко.
    const float sunset = 1.0f - smoothstep(0.0f, 0.35f, abs(toSun.y));
    const float horizonBand = pow(1.0f - elevation, 4.0f);
    const float3 sky = lerp(nightSky, daySky, daylight) +
        float3(0.30f, 0.09f, 0.015f) * sunset * daylight * horizonBand;

    // Угловой радиус диска около 0,27°; smoothstep сглаживает край.
    const float alignment = dot(direction, toSun);
    const float sunDisk = smoothstep(0.999985f, 0.99999f, alignment);
    // Широкое, слабое свечение — художественная приближённая дымка.
    const float glow = pow(saturate(alignment), 128.0f) * 0.22f;
    const float3 sun = sunColor * sunIntensity * (sunDisk * 12.0f + glow);
    return float4(ToDisplay(sky + sun), 1.0f);
}
