// Освещение считаем в линейном пространстве до вывода в RGBA8.
#include "mesh.hlsli"

Texture2D albedoTexture : register(t0);
SamplerState albedoSampler : register(s0);

float3 ToDisplay(float3 linearColor)
{
    // Reinhard сжимает яркость каждого канала: [0, +∞) -> [0, 1).
    const float3 radiance = max(linearColor, 0.0f);
    const float3 mapped = saturate(radiance / (1.0f + radiance));
    // Передаточная функция sRGB (IEC 61966-2-1): линейный участок возле нуля.
    return (mapped <= 0.0031308f)
        ? 12.92f * mapped
        : 1.055f * pow(mapped, 1.0f / 2.4f) - 0.055f;
}

// SV_Target — выход в render target (backbuffer swap chain'а).
float4 main(VertexOutput input) : SV_Target
{
    // Интерполяция меняет длину нормали, поэтому нормализуем её на пиксель.
    const float3 normal = normalize(input.normal);
    if (debugMode > 0.5f) {
        return float4(normal * 0.5f + 0.5f, 1.0f);
    }

    const float ambient = 0.2f; // упрощённый окружающий свет
    const float nDotL = saturate(dot(normal, toSun));
    const float4 albedo = albedoTexture.Sample(albedoSampler, input.uv) * baseColor;

    // H — половинный вектор между направлением на свет и на камеру.
    // Защита от нулевой длины нужна, если векторы противоположны или камера
    // находится точно в точке поверхности.
    const float3 toCamera = cameraPosition - input.worldPosition;
    const float3 viewDirection = toCamera * rsqrt(max(dot(toCamera, toCamera), 1e-8f));
    const float3 halfway = toSun + viewDirection;
    const float3 halfDirection = halfway * rsqrt(max(dot(halfway, halfway), 1e-8f));
    const float specular = (nDotL > 0.0f)
        ? specularStrength * pow(saturate(dot(normal, halfDirection)), shininess)
        : 0.0f;
    // Солнце окрашивает и рассеянный свет, и блик. Фоновый свет независим.
    const float3 direct = sunColor * sunIntensity * (albedo.rgb * nDotL + specular);
    return float4(ToDisplay(albedo.rgb * ambient + direct), albedo.a);
}
