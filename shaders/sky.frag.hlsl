// Приближённое безоблачное небо: художественный градиент, не физическая модель.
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

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    // UV -> clip на дальней плоскости -> мировая точка на луче.
    const float4 clip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 1.0f, 1.0f);
    const float4 world = mul(clip, invViewProj);
    const float3 direction = normalize(world.xyz / world.w - cameraPosition);

    const float3 sky = SkyRadiance(direction.y, daylight, toSun.y);

    // Угловой радиус диска около 0,27°; smoothstep сглаживает край.
    const float alignment = dot(direction, toSun);
    const float sunDisk = smoothstep(0.999985f, 0.99999f, alignment);
    // Широкое, слабое свечение — художественная приближённая дымка.
    const float glow = pow(saturate(alignment), 128.0f) * 0.22f;
    const float3 sun = sunColor * sunIntensity * (sunDisk * 12.0f + glow);
    return float4(ToDisplay(sky + sun), 1.0f);
}
