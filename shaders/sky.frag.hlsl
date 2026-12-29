// Небо, два слоя облачности и дальняя граница города.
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
    float3 p = frac(cell.xyx * float3(0.1031f, 0.1030f, 0.0973f));
    p += dot(p, p.yzx + 33.33f);
    return frac((p.x + p.y) * p.z);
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

// Поворот между масштабами разбивает осевые полосы исходной сетки.
float2 NextScale(float2 p)
{
    return float2(1.67f*p.x - 1.26f*p.y, 1.26f*p.x + 1.67f*p.y) + 13.7f;
}

float CloudMass(float2 p)
{
    return 0.55f * CloudNoise(p) + 0.29f * CloudNoise(NextScale(p))
         + 0.16f * CloudNoise(NextScale(NextScale(p)));
}

float3 Clouds(float3 ray, float3 background, float alignment)
{
    // Условные высоты 1,4 и 5 км. Кривизна слоя ограничивает дальность
    // пересечения у горизонта, а перенос задан в мировых координатах.
    float2 drift = wind.z * float2(1, 0.46f);
    float2 high = (cameraPosition.xz - drift * 1.65f + ray.xz * (5000 / sqrt(ray.y*ray.y + 0.012f)))
                * float2(0.00042f, 0.0016f);
    high.y += CloudNoise(high * 0.65f) * 0.8f;
    float veil = smoothstep(0.46f, 0.80f, CloudMass(high)) * 0.26f;
    float2 p = (cameraPosition.xz - drift + ray.xz * (1400 / sqrt(ray.y*ray.y + 0.004f))) / 850;
    float2 edge = NextScale(NextScale(NextScale(p)));
    float mass = CloudMass(p);
    float density = 0.81f * mass + 0.11f * CloudNoise(edge)
                  + 0.055f * CloudNoise(NextScale(edge)) + 0.025f * CloudNoise(NextScale(NextScale(edge)));
    float cover = smoothstep(0.48f, 0.61f, density + 0.18f * wind.w);
    // Проба в сторону солнца оценивает, сколько света закрывает соседняя часть облака.
    float shade = CloudMass(p + 0.27f * toSun.xz);
    float light = saturate(0.68f + 2.8f * (mass - shade) - 1.65f * (density - 0.5f));
    float rim = pow(saturate(alignment), 12) * (1 - cover) * 2.5f;
    float3 warm = lerp(float3(1.5f, 0.54f, 0.23f), float3(1.40f, 1.46f, 1.53f),
                       smoothstep(0, 0.35f, toSun.y));
    float3 base = lerp(float3(0.016f, 0.021f, 0.038f), float3(0.27f, 0.34f, 0.46f), daylight);
    float3 lit = lerp(base, warm, daylight);
    float3 color = lerp(background, lit, veil);
    color = lerp(color, lerp(base, lit, light) + lit * rim, cover * 0.98f);
    return lerp(background, color, smoothstep(0.018f, 0.16f, ray.y));
}

float3 Skyline(float3 ray, float3 sky)
{
    // Кольцо за границей квартала. Азимут замыкается через целое число
    // участков; при движении камеры меняется точка пересечения с кольцом.
    const float radius = 1900;
    float2 dir = normalize(ray.xz);
    float b = dot(cameraPosition.xz, dir);
    float t = sqrt(max(0, b*b + radius*radius - dot(cameraPosition.xz, cameraPosition.xz))) - b;
    if (t <= 0) return sky;
    float2 hit = cameraPosition.xz + dir * t;
    float y = cameraPosition.y + t * ray.y / length(ray.xz);
    float u = (atan2(hit.y, hit.x) / 6.2831853f + 0.5f) * 256;
    float id = floor(u) % 256;
    float height = Hash(float2(id, 17));
    float roof = 12 + floor(height * 14) * 3;
    float block = step(0.35f, height) * step(abs(frac(u) - 0.5f), 0.38f);
    float trees = 9 + 12 * CloudNoise(hit / 34) + 6 * CloudNoise(hit / 7);
    float silhouette = 1 - smoothstep(-1.6f, 1.6f, y - max(trees, block * roof));
    float3 distant = lerp(float3(0.006f, 0.009f, 0.018f), float3(0.16f, 0.23f, 0.29f), daylight);
    return lerp(sky, distant, silhouette * lerp(0.37f, 0.09f, rain));
}

#include "cube.hlsli"

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    // UV -> clip на дальней плоскости -> мировая точка на луче.
    const float4 clip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 1.0f, 1.0f);
    const float4 world = mul(clip, invViewProj);
    const float3 direction = bakeSky ? CubeDirection(uv) : normalize(world.xyz / world.w - cameraPosition);

    const float3 sky = SkyRadiance(direction, daylight, toSun);

    // Угловой радиус диска около 0,27°; smoothstep сглаживает край.
    const float alignment = dot(direction, toSun);
    const float diskAlignment = dot(direction, toLight);
    const float disk = smoothstep(0.999985f, 0.99999f, diskAlignment);
    // Солнечный ореол уже даёт Ми. Диски учитывает прямой свет, исключаем
    // их из обеих карт отражений, чтобы не получить второй блик.
    const float glow = lunar * pow(saturate(diskAlignment), 128.0f) * 0.22f;
    float3 color = sky;
    if (!bakeSky && probeCapture == 0)
        color += lightColor * lightIntensity * (disk * lerp(12.f, 24.f, lunar) + glow);

    if (cloudsEnabled > 0.5f && direction.y > 0.0f) {
        color = Clouds(direction, color, alignment);
    }
    color = lerp(color, OvercastSky(daylight), 0.62f * wind.w);
    if (bakeSky) {
        float3 ground = skyAmbient * 0.22 + lightColor * (0.045 * lightIntensity * saturate(toLight.y));
        return float4(lerp(ground, color, smoothstep(-0.09, 0, direction.y)), 1);
    }
    if (direction.y < 0.15f && direction.y > -0.999f) color = Skyline(direction, color);
    // В F2 постпроцесс выводит компоненты нормалей напрямую; кодируем небо
    // здесь, чтобы диагностический фон сохранил обычный вид.
    return float4(debugMode > 0.5f ? ToDisplay(color) : color, 1.0f);
}
