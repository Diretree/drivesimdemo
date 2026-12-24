// Освещение считаем в линейном пространстве до вывода в RGBA8.
#include "mesh.hlsli"
#include "sky.hlsli"

Texture2D albedoTexture : register(t0);
SamplerState albedoSampler : register(s0);
Texture2DArray<float> shadowMap : register(t1);
SamplerComparisonState shadowSampler : register(s1);

float SampleCascade(float3 worldPosition, uint cascade)
{
    const float4 clip = mul(float4(worldPosition, 1.0f), lightViewProj[cascade]);
    const float3 ndc = clip.xyz / clip.w;
    // В DX11 глубина уже в [0,1], а начало UV находится в левом верхнем углу.
    const float2 uv = ndc.xy * float2(0.5f, -0.5f) + 0.5f;
    if (any(uv < 0.0f) || any(uv > 1.0f) || ndc.z < 0.0f || ndc.z > 1.0f) {
        return 1.0f;
    }

    // PCF: усредняем результаты сравнений. Самплер дополнительно сглаживает
    // каждую выборку между четырьмя ближайшими текселями.
    float visibility = 0.0f;
    [unroll]
    for (int y = -1; y <= 1; ++y) {
        [unroll]
        for (int x = -1; x <= 1; ++x) {
            const float2 sampleUv = uv + float2(x, y) * shadowTexel;
            visibility += shadowMap.SampleCmpLevelZero(shadowSampler, float3(sampleUv, cascade), ndc.z);
        }
    }
    return visibility / 9.0f;
}

float SunVisibility(float3 worldPosition, float viewDepth)
{
    if (shadowTexel == 0.0f || viewDepth >= cascadeEnds.z) {
        return 1.0f;
    }
    const uint cascade = viewDepth < cascadeEnds.x ? 0 : (viewDepth < cascadeEnds.y ? 1 : 2);
    const float visibility = SampleCascade(worldPosition, cascade);
    // Последние 10% глубины каждого каскада отводим под плавный переход.
    // За последним каскадом прямой свет постепенно становится полным.
    const float endDepth = cascadeEnds[cascade];
    const float blend = smoothstep(0.9f * endDepth, endDepth, viewDepth);
    [branch]
    if (blend > 0.0f) {
        float next = 1.0f;
        [branch]
        if (cascade + 1 < kCascadeCount) {
            next = SampleCascade(worldPosition, cascade + 1);
        }
        return lerp(visibility, next, blend);
    }
    return visibility;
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
    // 0,4 — художественная сила фонового освещения; солнце учитывается отдельно.
    const float3 fromSky = 0.4f * lerp(horizon, zenith, 0.5f);
    // Земля отражает слабый свет снизу, а не светит так же ярко, как небо.
    const float3 fromGround = skyAmbient * 0.3f;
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
                float visibility, float3 ambientLight, out float3 ambient)
{
    // При нормальном падении обычный пластик отражает около 4% света.
    // У металла отражение окрашено, рассеянной составляющей нет.
    const float metal = saturate(metallic);
    const float3 f0 = lerp(0.04f.xxx, albedo, metal);
    const float3 diffuseColor = albedo * (1.0f - metal);
    // Приближение фонового света, без отражений окружающих объектов.
    ambient = ambientLight * (diffuseColor * (1.0f - f0) + f0);
    if (nDotL <= 0.0f || nDotV <= 0.0f) {
        return ambient;
    }

    // α = roughness². Нижний предел исключает сингулярность идеального зеркала.
    const float r = clamp(roughness, 0.05f, 1.0f);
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
                       float3 ambientLight, out float3 ambient)
{
    const float specular = (nDotL > 0.0f) ? specularStrength * pow(nDotH, shininess) : 0.0f;
    // Переводим интенсивность солнца в шкалу, в которой настраивали блики M3.
    const float3 direct = sunColor * (sunIntensity / kPi) * (albedo * nDotL + specular);
    ambient = albedo * ambientLight;
    return ambient + direct * visibility;
}

struct FragmentOutput
{
    float4 color : SV_Target0;  // линейный HDR-цвет
    float4 normal : SV_Target1; // мировая нормаль и признак поверхности
    float4 ambient : SV_Target2; // отдельно окружающий свет до SSAO
    float4 albedo : SV_Target3; // базовый цвет в линейном пространстве
    float4 material : SV_Target4; // metallic, roughness, сила и резкость блика
};

FragmentOutput main(VertexOutput input)
{
    // Интерполяция меняет длину нормали, поэтому нормализуем её на пиксель.
    const float3 normal = normalize(input.normal);
    FragmentOutput output;
    output.normal = float4(normal, 1.0f);
    output.ambient = 0.0f;
    const float4 albedo = albedoTexture.Sample(albedoSampler, input.uv) * baseColor;
    output.albedo = albedo;
    output.material = float4(metallic, roughness, specularStrength, shininess);
    if (debugMode > 0.5f) {
        output.color = float4(normal * 0.5f + 0.5f, 1.0f);
        return output;
    }

    const float nDotL = saturate(dot(normal, toSun));

    // H — половинный вектор между направлением на свет и на камеру.
    // Защита от нулевой длины нужна, если векторы противоположны или камера
    // находится точно в точке поверхности.
    const float3 toCamera = cameraPosition - input.worldPosition;
    const float3 viewDirection = toCamera * rsqrt(max(dot(toCamera, toCamera), 1e-8f));
    const float3 halfway = toSun + viewDirection;
    const float3 halfDirection = halfway * rsqrt(max(dot(halfway, halfway), 1e-8f));
    const float nDotH = saturate(dot(normal, halfDirection));
    // У перспективной матрицы DirectXMath clip.w — глубина вдоль взгляда
    // камеры. Из матрицы viewProj для неё нужен только четвёртый столбец.
    const float viewDepth = mul(float4(input.worldPosition, 1.0f), viewProj).w;
    const float visibility = nDotL > 0.0f ? SunVisibility(input.worldPosition, viewDepth) : 1.0f;
    const float3 ambientLight = AmbientFromSky(normal);
    float3 lighting;
    float3 ambient;
    if (usePbr > 0.5f) {
        lighting = ShadePbr(albedo.rgb, nDotL, saturate(dot(normal, viewDirection)),
                            nDotH, saturate(dot(viewDirection, halfDirection)), visibility, ambientLight, ambient);
    } else {
        lighting = ShadeBlinnPhong(albedo.rgb, nDotL, nDotH, visibility, ambientLight, ambient);
    }
    output.color = float4(lighting, albedo.a);
    output.ambient = float4(ambient, 1.0f);
    return output;
}
