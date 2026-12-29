// Deferred-проход: освещение видимых пикселей по данным геометрии.
#include "mesh.hlsli"
#include "sky.hlsli"

Texture2DArray<float> shadowMap : register(t1);
SamplerComparisonState shadowSampler : register(s1);
Texture2D<float4> normalBuffer : register(t4);
Texture2D<float> depthBuffer : register(t5);
Texture2D<float4> albedoBuffer : register(t8);
Texture2D<float4> materialBuffer : register(t9);
TextureCube<float4> carEnvironment : register(t11);
Texture2D<float> shadowHistoryDepth : register(t6);
Texture2D<float> shadowHistoryVisibility : register(t7);
Texture2D<float> shadowReactiveMask : register(t12);
SamplerState environmentSampler : register(s4);

cbuffer ShadowHistoryConstants : register(b2)
{
    row_major float4x4 shadowCurrentToPrevious;
    float shadowHistoryEnabled;
    float shadowHistoryActive;
    float shadowHistoryFeedback;
    float shadowHistoryPadding;
};

cbuffer StreetLights : register(b1)
{
    float4 lamps[8]; // xyz — положение, w — яркость с учётом времени суток и дальности
    float4 headlightCenter;
    float4 carForward;
    float4 carRight;
    float4 underbody;
    float4 footprint;
};

// Экранное затенение не видит днище за бампером. В системе кузова
// оцениваем перекрытие света скруглённым прямоугольником и четырьмя шинами.
float CarContact(float3 position, float3 normal)
{
    const float3 delta = position - underbody.xyz;
    if (underbody.w <= 0 || dot(delta, delta) > 10) return 1;
    const float3 up = cross(carForward.xyz, carRight.xyz);
    const float gap = -dot(delta, up);
    const float2 p = abs(float2(dot(delta, carRight.xyz), dot(delta, carForward.xyz)));
    const float2 edge = p - footprint.xy + 0.28f;
    const float outside = length(max(edge, 0)) + min(max(edge.x, edge.y), 0) - 0.28f;
    const float blur = 0.24f + max(0, gap);
    const float body = 1 - smoothstep(-blur, blur, outside);
    const float tire = 1 - smoothstep(0.06f, 0.32f, length(p - footprint.zw));
    const float weight = smoothstep(0, 0.08f, gap) * (1 - smoothstep(underbody.w, 0.68f, gap))
                       * saturate(dot(normal, up));
    return 1 - weight * (0.72f * body + 0.24f * tire);
}

float3 Headlights(float3 position, float3 normal)
{
    if (headlightCenter.w <= 0) return 0;
    const float3 delta = position - headlightCenter.xyz;
    const float along = dot(delta, carForward.xyz);
    if (along <= 0 || along >= 46) return 0;
    // Условный ближний свет: широкий пучок с мягкой верхней границей.
    // Считаем наклон в системе кузова, поэтому свет следует за подвеской.
    const float slope = dot(delta, cross(carForward.xyz, carRight.xyz)) / max(along, 0.1f);
    const float vertical = smoothstep(-0.48f, -0.15f, slope) * (1 - smoothstep(-0.025f, 0.015f, slope));
    const float range = (1 - smoothstep(25, 46, along)) / (1 + along * along * 0.004f);
    float light = 0;
    [unroll]
    for (int i = 0; i < 2; ++i) {
        const float3 beam = delta - carRight.xyz * (i == 0 ? -0.60f : 0.60f);
        const float across = abs(dot(beam, carRight.xyz)) / along;
        const float cone = 1 - smoothstep(0.10f, 0.48f, across);
        light += cone * saturate(dot(normal, -normalize(beam)));
    }
    return float3(1, 0.95f, 0.83f) * (light * vertical * range * headlightCenter.w * 5);
}

float3 LocalLight(float3 position, float3 normal, float3 ray, float gloss, out float3 highlights)
{
    highlights = 0;
    if (lamps[0].w <= 0) return 0;
    float illumination = 0;
    float reflection = 0;
    [unroll]
    for (int i = 0; i < 8; ++i) {
        float3 delta = lamps[i].xyz - position;
        float d2 = max(dot(delta, delta), 1);
        float3 direction = delta * rsqrt(d2);
        // Лампа направлена вниз, мягкая граница пятна на расстоянии 17 м.
        float falloff = saturate(1 - d2 / (17 * 17));
        float cone = smoothstep(0.28f, 0.72f, direction.y);
        const float strength = lamps[i].w * cone * falloff * falloff * 48 / d2;
        illumination += strength * saturate(dot(direction, normal));
        if (gloss > 0) {
            // Лампа имеет конечный размер. Пятно расширяется вблизи фонаря
            // и на более шероховатых деталях.
            const float width = 0.001f + 0.08f / d2 + 0.035f * (1 - gloss);
            reflection += strength * exp((saturate(dot(ray, direction)) - 1) / width);
        }
    }
    highlights = reflection * float3(1, 0.77f, 0.53f) * (12 * gloss);
    return illumination * float3(1, 0.68f, 0.36f);
}

// Диск Пуассона в пределах единичного радиуса.
static const float2 kDisk[16] = {
    float2(-0.15, 0.06), float2(0.27,-0.13), float2(-0.39,-0.29), float2(0.13, 0.35),
    float2(-0.41, 0.46), float2(0.53, 0.20), float2(0.00,-0.54), float2(-0.71, 0.09),
    float2(0.41,-0.58), float2(0.50, 0.66), float2(-0.15, 0.85), float2(-0.51,-0.76),
    float2(0.87,-0.29), float2(-0.84,-0.36), float2(0.89, 0.34), float2(0.12,-0.95)
};

float SampleCascade(float3 worldPosition, float3 offset, float2 rotation, uint cascade)
{
    worldPosition += offset * worldTexels[cascade];
    const float4 clip = mul(float4(worldPosition, 1.0f), lightViewProj[cascade]);
    const float3 ndc = clip.xyz / clip.w;
    // В DX11 глубина уже в [0,1], а начало UV находится в левом верхнем углу.
    const float2 uv = ndc.xy * float2(0.5f, -0.5f) + 0.5f;
    if (any(uv < 0.0f) || any(uv > 1.0f) || ndc.z < 0.0f || ndc.z > 1.0f) {
        return 1.0f;
    }

    [branch]
    if (pcfRadius <= 0)
        return shadowMap.SampleCmpLevelZero(shadowSampler, float3(uv, cascade), ndc.z);
    // У дальних слоёв крупнее тексели, поэтому сужаем ядро.
    const float4 scales = float4(1, 0.85, 0.7, 0.55);
    const float2 axis = rotation * (min(pcfRadius, 2) * scales[cascade] * shadowTexel);
    float visibility = 0.0f;
    [unroll]
    for (int i = 0; i < 16; ++i) {
        const float2 sampleUv = uv + kDisk[i].x * axis + kDisk[i].y * float2(-axis.y, axis.x);
        visibility += shadowMap.SampleCmpLevelZero(shadowSampler, float3(sampleUv, cascade), ndc.z);
    }
    return visibility / 16;
}

float SunVisibility(float3 worldPosition, float viewDepth, float3 normal, float2 pixel)
{
    if (shadowTexel == 0.0f || viewDepth >= cascadeEnds.w) {
        return 1.0f;
    }
    const uint cascade = viewDepth < cascadeEnds.x ? 0 : (viewDepth < cascadeEnds.y ? 1 :
                         (viewDepth < cascadeEnds.z ? 2 : 3));
    // Interleaved gradient noise: поворот закреплён за пикселем, без смены фазы в кадре.
    const float noise = frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
    float2 rotation;
    sincos(6.2831853f * noise, rotation.y, rotation.x);
    const float cosine = dot(normal, toSun);
    const float3 offset = normal * (sign(cosine) * 0.65f * sqrt(saturate(1 - cosine*cosine)));
    const float visibility = SampleCascade(worldPosition, offset, rotation, cascade);
    // Последние 10% глубины каждого каскада отводим под плавный переход.
    // За последним каскадом прямой свет постепенно становится полным.
    const float endDepth = cascadeEnds[cascade];
    const float blend = smoothstep(blendStarts[cascade], endDepth, viewDepth);
    [branch]
    if (blend > 0.0f) {
        float next = 1.0f;
        [branch]
        if (cascade + 1 < kCascadeCount) {
            next = SampleCascade(worldPosition, offset, rotation, cascade + 1);
        }
        return lerp(visibility, next, blend);
    }
    return visibility;
}

// Короткий луч в метрах. Сравниваем линейную глубину и отбрасываем
// попадания в собственную касательную плоскость при округлении до пикселя.
float ContactVisibility(float4 origin, float3 worldPosition, float3 normal, float2 size)
{
    const float4 ray = mul(float4(toSun * contactLength, 0), viewProj);
    const float fade = 1 - smoothstep(8, 16, origin.w);
    [loop]
    for (int i = 1; i <= 8; ++i) {
        const float t = i / 8.0f;
        const float4 p = origin + ray * t;
        if (p.w <= 0 || p.z <= 0 || any(abs(p.xy) >= p.w)) break;
        const int2 coord = int2((p.xy / p.w * float2(0.5, -0.5) + 0.5) * size);
        const float z = depthBuffer.Load(int3(coord, 0));
        if (z >= 1) continue;
        const float2 ndc = ((coord + 0.5) / size - 0.5) * float2(2, -2);
        const float4 hit = mul(float4(ndc, z, 1), invViewProj);
        const float delta = p.w - 1 / hit.w;
        if (delta > 0.002 && delta < contactThickness &&
            dot(hit.xyz / hit.w - worldPosition, normal) > 0.003) {
            return 1 - fade * (1 - smoothstep(0.65, 1, t));
        }
    }
    return 1;
}

static const float kPi = 3.14159265f;

float3 AmbientFromSky(float3 normal)
{
    // Цвета берутся из той же функции, что рисует небо. Направленная
    // полусферическая оценка не заменяет точное интегрирование всего неба.
    // Усредняем горизонт в сторону солнца и в противоположную сторону.
    const float2 horizontal = toSun.xz * rsqrt(max(dot(toSun.xz, toSun.xz), 1e-6f));
    const float3 horizonDirection = float3(horizontal.x, 0.0f, horizontal.y);
    const float3 horizon = 0.5f * (SkyRadiance(horizonDirection, daylight, toSun) +
                                   SkyRadiance(-horizonDirection, daylight, toSun));
    const float3 zenith = SkyRadiance(float3(0.0f, 1.0f, 0.0f), daylight, toSun);
    // Верхние поверхности видят больше синего неба, боковые — светлый
    // горизонт. При дожде преобладает равномерный свет облачного слоя.
    const float3 clear = lerp(horizon, zenith, 0.46f + 0.25f * saturate(normal.y));
    const float3 fromSky = lerp(clear * 0.48f, OvercastSky(daylight) * 0.66f, wind.w);
    // Тёплая подсветка снизу от освещённого грунта ослабевает к закату.
    const float3 bounce = float3(0.15f, 0.125f, 0.09f) * sunColor * (sunIntensity * saturate(toSun.y) / kPi);
    const float3 fromGround = skyAmbient * 0.22f + bounce;
    return lerp(fromGround, fromSky, saturate(normal.y * 0.5f + 0.5f));
}

float DistributionGGX(float nDotH, float alphaSq)
{
    // D: доля микрограней, ориентированных для отражения света в камеру.
    const float d = nDotH * nDotH * (alphaSq - 1.0f) + 1.0f;
    return alphaSq / (kPi * d * d);
}

float SmithGGX(float nDotX, float alphaSq)
{
    // G1: видимость микрограней с одного направления (к камере или к свету).
    return 2.0f * nDotX / (nDotX + sqrt(alphaSq + (1.0f - alphaSq) * nDotX * nDotX));
}

float3 FresnelSchlick(float vDotH, float3 f0)
{
    // При скользящем угле отражается почти весь падающий свет.
    const float t = 1.0f - vDotH;
    return f0 + (1.0f - f0) * (t * t * t * t * t);
}

float3 ShadePbr(float3 albedo, float nDotL, float nDotV, float nDotH, float vDotH,
                float visibility, float3 ambientLight, float metallicValue,
                float roughnessValue, out float3 ambient)
{
    // При нормальном падении обычный пластик отражает около 4% света.
    // У металла отражение окрашено, рассеянной составляющей нет.
    const float metal = saturate(metallicValue);
    const float3 f0 = lerp(0.04f.xxx, albedo, metal);
    const float3 diffuseColor = albedo * (1.0f - metal);
    // Приближение фонового света, без отражений окружающих объектов.
    ambient = ambientLight * (diffuseColor * (1.0f - f0) + f0);
    if (nDotL <= 0.0f || nDotV <= 0.0f) {
        return ambient;
    }

    // α = roughness². Нижний предел исключает сингулярность идеального зеркала.
    const float r = clamp(roughnessValue, 0.05f, 1.0f);
    const float alpha = r * r;
    const float alphaSq = alpha * alpha;
    const float distribution = DistributionGGX(nDotH, alphaSq);
    const float geometry = SmithGGX(nDotL, alphaSq) * SmithGGX(nDotV, alphaSq);
    const float3 fresnel = FresnelSchlick(vDotH, f0);
    // Прямой свет: отражённая доля F уже не участвует в диффузном рассеянии.
    const float3 diffuse = (1.0f - fresnel) * diffuseColor / kPi;
    const float3 specular = distribution * geometry * fresnel / (4.0f * nDotV * nDotL);
    return ambient + (diffuse + specular) * sunColor * sunIntensity * nDotL * visibility;
}

float3 ShadeBlinnPhong(float3 albedo, float nDotL, float nDotH, float visibility,
                       float3 ambientLight, float strength, float exponent, out float3 ambient)
{
    const float specular = (nDotL > 0.0f) ? strength * pow(nDotH, exponent) : 0.0f;
    // Переводим интенсивность солнца в шкалу, в которой настраивали блики M3.
    const float3 direct = sunColor * (sunIntensity / kPi) * (albedo * nDotL + specular);
    ambient = albedo * ambientLight;
    return ambient + direct * visibility;
}

struct FragmentOutput
{
    float4 color : SV_Target0;  // линейный HDR-цвет
    float4 ambient : SV_Target1; // отдельно окружающий свет до SSAO
    float shadow : SV_Target2;
    float shadowDepth : SV_Target3;
};

FragmentOutput main(float4 position : SV_Position)
{
    const int2 pixel = int2(position.xy);
    const float4 savedNormal = normalBuffer.Load(int3(pixel, 0));
    // Вне геометрии сохраняем небо, которое было нарисовано ранее.
    clip(savedNormal.a - 0.5f);
    const float3 normal = normalize(savedNormal.xyz);
    FragmentOutput output;
    output.ambient = 0.0f;
    output.shadow = 1.0f;
    output.shadowDepth = 1.0f;
    if (debugMode > 0.5f) {
        output.color = float4(normal * 0.5f + 0.5f, 1.0f);
        return output;
    }

    const float4 albedo = albedoBuffer.Load(int3(pixel, 0));
    const float4 material = materialBuffer.Load(int3(pixel, 0));
    uint width, height;
    depthBuffer.GetDimensions(width, height);
    const float2 uv = position.xy / float2(width, height);
    const float depth = depthBuffer.Load(int3(pixel, 0));
    const float4 clipPosition = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, depth, 1.0f);
    const float4 world = mul(clipPosition, invViewProj);
    const float3 worldPosition = world.xyz / world.w;
    const float nDotL = saturate(dot(normal, toSun));

    // H — половинный вектор между направлением на свет и на камеру.
    // Защита от нулевой длины нужна, если векторы противоположны или камера
    // находится точно в точке поверхности.
    const float3 toCamera = cameraPosition - worldPosition;
    const float3 viewDirection = toCamera * rsqrt(max(dot(toCamera, toCamera), 1e-8f));
    const float3 halfway = toSun + viewDirection;
    const float3 halfDirection = halfway * rsqrt(max(dot(halfway, halfway), 1e-8f));
    const float nDotH = saturate(dot(normal, halfDirection));
    // У перспективной матрицы DirectXMath clip.w — глубина вдоль взгляда
    // камеры. Из матрицы viewProj для неё нужен только четвёртый столбец.
    const float viewDepth = mul(float4(worldPosition, 1.0f), viewProj).w;
    const bool leaf = material.w == 0;
    float visibility = nDotL > 0.0f || leaf ? SunVisibility(worldPosition, viewDepth, normal, position.xy) : 1.0f;
    [branch]
    if (shadowTexel > 0 && contactLength > 0 && viewDepth < 16 && visibility > 0 && nDotL > 0)
        visibility = min(visibility, ContactVisibility(clipPosition * viewDepth, worldPosition, normal, float2(width, height)));
    // История применяется только к видимости солнца, не к цвету и текстурам.
    const bool reactive = shadowHistoryActive > 0.5f && shadowReactiveMask.Load(int3(pixel, 0)) > 0.5f;
    output.shadowDepth = reactive ? -depth : depth;
    if (shadowHistoryEnabled > 0.5f && !reactive && shadowTexel > 0) {
        const float4 previous = mul(clipPosition, shadowCurrentToPrevious);
        if (previous.w > 0) {
            const float3 ndc = previous.xyz / previous.w;
            const float2 previousUv = ndc.xy * float2(0.5f, -0.5f) + 0.5f;
            if (all(previousUv >= 0) && all(previousUv < 1) && ndc.z >= 0 && ndc.z <= 1) {
                const int2 previousPixel = int2(previousUv * float2(width, height));
                const float previousDepth = shadowHistoryDepth.Load(int3(previousPixel, 0));
                // Не используем динамические объекты и открывшиеся поверхности.
                if (previousDepth > 0 && previousDepth < 1 && abs(previousDepth - ndc.z) < 0.0002f) {
                    const float oldVisibility = shadowHistoryVisibility.Load(int3(previousPixel, 0));
                    const float difference = abs(oldVisibility - visibility);
                    // При резком изменении меньше задерживаем движущуюся тень.
                    const float weight = shadowHistoryFeedback * (1 - smoothstep(0.15f, 0.65f, difference));
                    visibility = lerp(visibility, oldVisibility, weight);
                }
            }
        }
    }
    output.shadow = visibility;
    const float3 ambientLight = AmbientFromSky(normal);
    float3 lighting;
    float3 ambient;
    const float3 ray = reflect(-viewDirection, normal);
    float gloss = 0;
    if (usePbr > 0.5f) {
        lighting = ShadePbr(albedo.rgb, nDotL, saturate(dot(normal, viewDirection)),
                            nDotH, saturate(dot(viewDirection, halfDirection)), visibility, ambientLight,
                            material.x, material.y, ambient);
        [branch]
        if (savedNormal.a < 1.0f) {
            // Лак и стёкла отражают больше при взгляде вдоль поверхности.
            // Для металлов блик окрашен в цвет сплава. Размытие по mip —
            // приближение свёртки отражения с распределением микрограней.
            const float metal = saturate(material.x);
            const float rough = saturate(material.y);
            const float coat = saturate((savedNormal.a - 0.55f) / 0.4f);
            gloss = 1 - rough;
            const float3 environment = carEnvironment.SampleLevel(environmentSampler, ray, rough * 7).rgb;
            const float3 f0 = lerp(0.04f.xxx, albedo.rgb, metal);
            const float nDotV = saturate(dot(normal, viewDirection));
            const float3 specular = FresnelSchlick(nDotV, f0);
            // Заменяем постоянную зеркальную часть фонового света картой.
            const float3 diffuse = ambientLight * albedo.rgb * (1 - metal) * (1 - specular);
            lighting += diffuse - ambient + environment * specular * (1 - 0.45f * rough);
            // Прозрачный лак с отдельной узкой долей отражения. Свет,
            // отражённый лаком, уже не достигает нижнего слоя краски.
            const float coatF = coat * FresnelSchlick(nDotV, 0.04f.xxx).x;
            const float3 clear = carEnvironment.SampleLevel(environmentSampler, ray, 0.6f).rgb;
            lighting = lerp(lighting, clear, coatF);
            ambient = diffuse * (1 - coatF);
        }
    } else {
        lighting = ShadeBlinnPhong(albedo.rgb, nDotL, nDotH, visibility, ambientLight,
                                   material.z, max(material.w, 1), ambient);
    }
    // Рассеянный свет, проходящий через лист со стороны солнца.
    if (leaf) lighting += albedo.rgb * sunColor * (0.17f * sunIntensity * visibility * saturate(-dot(normal, toSun)));
    float3 highlights;
    const float3 local = LocalLight(worldPosition, normal, ray, gloss, highlights) + Headlights(worldPosition, normal);
    float3 color = lighting + albedo.rgb * (albedo.a + local) + highlights;
    if (ssaoEnabled > 0) {
        const float contact = CarContact(worldPosition, normal);
        color *= contact;
        ambient *= contact;
    }
    // Воздушная перспектива в метрах. SSAO затемняет только дошедший до
    // камеры свет поверхности, поэтому ослабляем и отдельный канал ambient.
    const float path = max(0, length(toCamera) - 25);
    // Условный приземный слой: плотность в середине луча вдвое меньше
    // на высоте 55 м. С обзорной камеры квартал остаётся различимым.
    const float density = exp2(-max(0, cameraPosition.y + worldPosition.y) / 110);
    const float transmission = exp2(-path * density * lerp(0.00085f, 0.0024f, rain));
    if (path > 0) {
        const float3 air = lerp(SkyRadiance(-viewDirection, daylight, toSun), OvercastSky(daylight), rain);
        color = lerp(air, color, transmission);
    }
    output.color = float4(color, 1.0f);
    output.ambient = float4(ambient * transmission, 1.0f);
    return output;
}
