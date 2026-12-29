// Deferred-проход: освещение видимых пикселей по данным геометрии.
#include "mesh.hlsli"
#include "sky.hlsli"
#include "volume.hlsli"
#include "street-lights.hlsli"

Texture2DArray<float> shadowMap : register(t1);
Texture2DArray<float> spotMap : register(t33);
SamplerComparisonState shadowSampler : register(s1);
Texture2D<float4> normalBuffer : register(t4);
Texture2D<float> depthBuffer : register(t5);
Texture2D<float4> albedoBuffer : register(t8);
Texture2D<float4> materialBuffer : register(t9);
TextureCube<float4> carEnvironment : register(t11);
TextureCubeArray<float4> facadeEnvironment : register(t32);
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
    float4 shadowCarSphere;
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

// В normal.a фасадное стекло занимает интервал между фоном и лаком машины.
bool IsWindow(float marker)
{
    return marker > .50f && marker < .54f;
}

float2 FacadeCoordinates(FacadeProbe probe, float3 position)
{
    float2 d = position.xz-probe.wall.xy;
    float2 n = probe.front.xy;
    return float2(dot(d,float2(-n.y,n.x)),dot(d,n));
}

float3 FacadeReflection(float3 position, float3 normal, float3 ray, float rough, float3 fallback)
{
    [loop]
    for (int i=0; i<4; ++i) {
        FacadeProbe probe = facades[i];
        float2 local = FacadeCoordinates(probe,position);
        float2 n = probe.front.xy;
        if (probe.wall.z <= 0 || abs(local.x) > probe.wall.z || abs(local.y) > (i==0 ? 2.3f : 1.2f) ||
            dot(normal.xz,n) < .94f || position.y > probe.front.w+1) continue;

        // AABB охватывает фасад, дорогу и противоположный тротуар.
        float2 center = probe.wall.xy + n*15;
        float2 extent = abs(n.yx)*(probe.wall.z+6) + abs(n)*17;
        float3 lo = float3(center.x-extent.x,0,center.y-extent.y);
        float3 hi = float3(center.x+extent.x,22,center.y+extent.y);
        float3 positive = step(0,ray);
        float3 distance = (lerp(lo,hi,positive)-position) * (positive*2-1) / max(abs(ray),1e-5f);
        float t = min(distance.x,min(distance.y,distance.z));
        float3 eye = float3(probe.wall.x,probe.wall.w,probe.wall.y)+float3(n.x,0,n.y)*3;
        float3 corrected = position + ray*max(t,0) - eye;
        return facadeEnvironment.SampleLevel(environmentSampler,float4(corrected,i),rough*8).rgb;
    }
    return fallback;
}

// Группируем соседние секции первого этажа в отрезки по 3 м.
// Яркость берём с видимого стекла после расчёта штор и переплётов.
float LineSpill(FacadeProbe probe, float2 local, float2 size, float3 position, float3 normal)
{
    float2 n = probe.front.xy;
    float2 tangent = float2(-n.y,n.x);
    float strength = 0;
    float group = floor(local.x/3)*3 + 1.5f;
    [loop]
    for (int j=-2; j<=2; ++j) {
        float start = max(group+3*j-1.5f,-probe.wall.z);
        float end = min(group+3*j+1.5f,probe.wall.z);
        if (end <= start) continue;
        float2 pointXZ = probe.wall.xy+tangent*clamp(local.x,start,end)+n*(probe.front.z+.12f);
        float3 delta = float3(pointXZ.x,probe.wall.w,pointXZ.y)-position;
        float d2 = max(dot(delta,delta),.01f);
        float facing = dot(normal,delta);
        if (facing <= 0 || d2 >= 20.25f) continue;
        float emission = 0;
        [unroll]
        for (int k=0; k<4; ++k) {
            float2 xz = probe.wall.xy + tangent*lerp(start,end,(k+.5f)*.25f) + n*probe.front.z;
            float3 source = float3(xz.x,probe.wall.w + (k%2==0 ? -.21f : .21f),xz.y);
            float4 p = mul(float4(source,1),viewProj);
            if (p.w <= 0 || any(abs(p.xy) >= p.w)) continue;
            int3 pixel = int3((p.xy/p.w*float2(.5f,-.5f)+.5f)*size,0);
            float4 glass = normalBuffer.Load(pixel);
            if (!IsWindow(glass.a) || dot(glass.xz,n) < .94f) continue;
            float4 hit = mul(float4(p.xy/p.w,depthBuffer.Load(pixel),1),invViewProj);
            if (abs(1/hit.w-p.w) < .25f) emission += albedoBuffer.Load(pixel).a;
        }
        strength += emission*.25f*facing*rsqrt(d2)*(1-smoothstep(.25f,20.25f,d2))/(1+.28f*d2);
    }
    return strength;
}

float3 WindowSpill(float2 uv, float2 size, float3 position, float3 normal, float viewDepth)
{
    float strength = 0;
    float fade = 1-smoothstep(60,78,viewDepth);
    [loop]
    for (int j=0; j<4; ++j) {
        FacadeProbe probe = facades[j];
        float2 local = FacadeCoordinates(probe,position);
        // Остекление входа гимназии выступает из плоскости классов.
        if (j==0 && abs(local.x+6)<6) {
            probe.front.z = 1.93f;
            probe.wall.w = 2.26f;
            if (local.y < 1.81f) continue;
        }
        if (probe.wall.z <= 0 || abs(local.x) > probe.wall.z || local.y < 0 ||
            local.y > 4.5f+probe.front.z || abs(position.y-probe.wall.w) > 4.5f) continue;
        strength += LineSpill(probe,local,size,position,normal)*5;
    }
    float2 scale = .5f * length(float3(viewProj._12,viewProj._22,viewProj._32))
                 * float2(size.y/size.x,1) / max(viewDepth,1);
    static const float2 offsets[7] = {
        float2(0,.35),float2(-.35,0),float2(.35,0),float2(0,1.35),
        float2(-.84,1.65),float2(.84,1.65),float2(0,2.4)
    };
    [loop]
    for (int i=0; i<7; ++i) {
        float2 sampleUv = uv + offsets[i]*scale*float2(1,-1);
        int3 coord = int3(sampleUv*size,0);
        float4 source = normalBuffer.Load(coord);
        if (!IsWindow(source.a)) continue;
        float4 clip = float4(sampleUv*float2(2,-2)+float2(-1,1),depthBuffer.Load(coord),1);
        float4 world = mul(clip, invViewProj);
        float3 delta = world.xyz/world.w-position;
        float d2 = max(dot(delta,delta),.01f);
        float facing = dot(normal,delta)*rsqrt(d2);
        if (facing <= 0 || dot(source.xyz,delta) >= 0) continue;
        float front = smoothstep(0,.16f,-dot(source.xyz,delta));
        strength += albedoBuffer.Load(coord).a * facing * front * (1-smoothstep(.25f,12.25f,d2));
    }
    return float3(1,.57f,.27f)*(.095f*strength*fade);
}

float SpotVisibility(int slice, float3 position, float3 normal, float3 toLamp)
{
    const float4 p = mul(float4(position + normal * .015f, 1), spotLightViewProj[slice]);
    if (p.z <= 0 || p.z >= p.w || any(abs(p.xy) >= p.w)) return 1;
    const float2 uv = p.xy / p.w * float2(.5f, -.5f) + .5f;
    const float2 edge = min(uv, 1-uv);
    const float coverage = smoothstep(0, .04f, min(edge.x, edge.y));
    // На наклонной поверхности глубина меняется даже внутри диска PCF.
    // Градиент z/w по UV из уравнения касательной плоскости в системе фонаря.
    const float2 n = mul(float4(normal, 0), spotLightViewProj[slice]).xy;
    const float invScale = tan(radians(114.f) * .5f);
    const float depthScale = .8f * 24.f / (24.f - .8f);
    const float2 slope = n * float2(2,-2) * (depthScale * invScale * invScale)
                       / max(.5f, dot(normal, toLamp) - .015f);
    const float depth = p.z/p.w - .5f * (abs(slope.x) + abs(slope.y)) / 1024;
    // Диск Фогеля: постоянный рисунок относительно карты, без шума между кадрами.
    float visibility = 0;
    [unroll]
    for (int j = 0; j < 9; ++j) {
        const float angle = j * 2.39996323f;
        const float2 offset = float2(cos(angle), sin(angle)) * sqrt((j+.5f)/9) * (1.2f/1024);
        visibility += spotMap.SampleCmpLevelZero(shadowSampler, float3(uv+offset, slice),
                                                 depth + dot(slope, offset));
    }
    return lerp(1, visibility / 9, coverage);
}

float3 LocalLight(float3 position, float3 normal, float3 ray, float gloss, float3 view,
                  out float3 highlights)
{
    highlights = 0;
    if (lampPower <= 0) return 0;
    float illumination = 0;
    float reflection = 0;
    float haze = 0;
    float mist = max(rain,smoothstep(.002f,.012f,fogDensity))*(1-daylight);
    float pathLength = length(cameraPosition-position);
    [loop]
    for (int i = 0; i < 8; ++i) {
        float3 delta = lamps[i].xyz - position;
        float d2 = max(dot(delta, delta), 1);
        float3 direction = delta * rsqrt(d2);
        float strength = LampStrength(i,direction,d2);
        int slice = lampAxes[i].shadowSlice;
        [branch]
        if (slice >= 0 && strength > 0 && dot(direction,normal) > 0)
            strength *= SpotVisibility(slice, position, normal, delta);
        // Ближайшая к светильнику точка видимого отрезка луча в дымке.
        if (mist > 0) {
            float3 miss = delta - view*clamp(dot(delta,view),0,pathLength);
            haze += lamps[i].w * exp2(-dot(miss,miss)*.82f);
        }
        illumination += strength * saturate(dot(direction, normal));
        if (gloss > 0) {
            // Лампа имеет конечный размер. Пятно расширяется вблизи фонаря
            // и на более шероховатых деталях.
            const float width = 0.001f + 0.08f / d2 + 0.035f * (1 - gloss);
            reflection += strength * exp((saturate(dot(ray, direction)) - 1) / width);
        }
    }
    highlights = kLampColor * (reflection*10*gloss + .085f*mist*haze);
    return illumination * kLampColor;
}

// Фиксированный диск Фогеля: радиус sqrt((i + 0.5) / 9), шаг 137,508°.
static const float2 kDisk[9] = {
    float2(0.23570,0), float2(-0.30103,0.27577), float2(0.04608,-0.52503),
    float2(0.37943,0.49490), float2(-0.69630,-0.12316), float2(0.65960,-0.41958),
    float2(-0.22063,0.82070), float2(-0.42075,-0.81012), float2(0.91285,0.33337)
};

float SampleCascade(float3 worldPosition, float3 offset, inout uint cascade)
{
    float3 ndc = 0;
    float2 uv = 0;
    // До первой подходящей проекции проверяем только координаты, без чтения карты.
    [loop]
    for (; cascade < kCascadeCount; ++cascade) {
        const float3 receiver = worldPosition + offset * worldTexels[cascade];
        const float4 clip = mul(float4(receiver, 1.0f), lightViewProj[cascade]);
        ndc = clip.xyz / clip.w;
        uv = ndc.xy * float2(0.5f, -0.5f) + 0.5f;
        if (all(uv > 0.001f) && all(uv < 0.999f) && ndc.z >= 0 && ndc.z <= 1)
            break;
    }
    if (cascade >= kCascadeCount) return 1.0f;

    [branch]
    if (pcfRadius <= 0)
        return shadowMap.SampleCmpLevelZero(shadowSampler, float3(uv, cascade), ndc.z);
    const float4 scales = float4(1, 0.85, 0.7, 0.55);
    const float radius = min(pcfRadius, 2) * scales[cascade] * shadowTexel;
    float visibility = 0.0f;
    [unroll]
    for (int i = 0; i < 9; ++i) {
        const float2 sampleUv = uv + kDisk[i] * radius;
        visibility += shadowMap.SampleCmpLevelZero(shadowSampler, float3(sampleUv, cascade), ndc.z);
    }
    return visibility / 9;
}

float SunVisibility(float3 worldPosition, float viewDepth, float3 normal)
{
    if (shadowTexel == 0.0f || viewDepth >= cascadeEnds.w) {
        return 1.0f;
    }
    uint cascade = viewDepth < cascadeEnds.x ? 0 : (viewDepth < cascadeEnds.y ? 1 :
                         (viewDepth < cascadeEnds.z ? 2 : 3));
    const float cosine = dot(normal, toLight);
    const float3 offset = normal * (sign(cosine) * 0.65f * sqrt(saturate(1 - cosine*cosine)));
    const float visibility = SampleCascade(worldPosition, offset, cascade);
    if (cascade >= kCascadeCount) return 1.0f;
    // Последние 10% глубины каждого каскада отводим под плавный переход.
    // За последним каскадом прямой свет постепенно становится полным.
    const float endDepth = cascadeEnds[cascade];
    const float blend = smoothstep(blendStarts[cascade], endDepth, viewDepth);
    [branch]
    if (blend > 0.0f) {
        float next = 1.0f;
        [branch]
        if (cascade + 1 < kCascadeCount) {
            uint nextCascade = cascade + 1;
            next = SampleCascade(worldPosition, offset, nextCascade);
            if (nextCascade >= kCascadeCount) return visibility;
        }
        return lerp(visibility, next, blend);
    }
    return visibility;
}

// Короткий луч в метрах. Сравниваем линейную глубину и отбрасываем
// попадания в собственную касательную плоскость при округлении до пикселя.
float ContactVisibility(float4 origin, float3 worldPosition, float3 normal, float2 size,
                        float3 segment, float thickness, float fade)
{
    const float4 ray = mul(float4(segment, 0), viewProj);
    const int steps = 8;
    [loop]
    for (int i = 1; i <= steps; ++i) {
        const float t = float(i) / steps;
        const float4 p = origin + ray * t;
        if (p.w <= 0 || p.z <= 0 || any(abs(p.xy) >= p.w)) break;
        const float2 uv = p.xy / p.w * float2(0.5, -0.5) + 0.5;
        const int2 coord = int2(uv * size);
        const float z = depthBuffer.Load(int3(coord, 0));
        if (z >= 1) continue;
        const float2 ndc = ((coord + 0.5) / size - 0.5) * float2(2, -2);
        const float4 hit = mul(float4(ndc, z, 1), invViewProj);
        const float delta = p.w - 1 / hit.w;
        if (delta > 0.002 && delta < thickness &&
            dot(hit.xyz / hit.w - worldPosition, normal) > 0.003) {
            return 1 - fade * (1 - smoothstep(0.65, 1, t));
        }
    }
    return 1;
}

static const float kPi = 3.14159265f;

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
    return ambient + (diffuse + specular) * lightColor * lightIntensity * nDotL * visibility;
}

float3 ShadeBlinnPhong(float3 albedo, float nDotL, float nDotH, float visibility,
                       float3 ambientLight, float strength, float exponent, out float3 ambient)
{
    const float specular = (nDotL > 0.0f) ? strength * pow(nDotH, exponent) : 0.0f;
    // Переводим интенсивность солнца в шкалу, в которой настраивали блики M3.
    const float3 direct = lightColor * (lightIntensity / kPi) * (albedo * nDotL + specular);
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
    const float nDotL = saturate(dot(normal, toLight));

    // H — половинный вектор между направлением на свет и на камеру.
    // Защита от нулевой длины нужна, если векторы противоположны или камера
    // находится точно в точке поверхности.
    const float3 toCamera = cameraPosition - worldPosition;
    const float3 viewDirection = toCamera * rsqrt(max(dot(toCamera, toCamera), 1e-8f));
    const float3 halfway = toLight + viewDirection;
    const float3 halfDirection = halfway * rsqrt(max(dot(halfway, halfway), 1e-8f));
    const float nDotH = saturate(dot(normal, halfDirection));
    // У перспективной матрицы DirectXMath clip.w — глубина вдоль взгляда
    // камеры. Из матрицы viewProj для неё нужен только четвёртый столбец.
    const float viewDepth = mul(float4(worldPosition, 1.0f), viewProj).w;
    const bool leaf = material.w == 0;
    float visibility = nDotL > 0.0f || leaf ? SunVisibility(worldPosition, viewDepth, normal) : 1.0f;
    [branch]
    if (shadowTexel > 0 && contactLength > 0 && viewDepth < 16 && visibility > 0 && nDotL > 0)
        visibility = min(visibility, ContactVisibility(clipPosition * viewDepth, worldPosition, normal,
            float2(width,height),toLight*contactLength,contactThickness,1-smoothstep(8,16,viewDepth)));
    // История применяется только к видимости солнца, не к цвету и текстурам.
    bool reactive = shadowHistoryActive > 0.5f && shadowReactiveMask.Load(int3(pixel, 0)) > 0.5f;
    if (shadowHistoryActive > 0.5f && shadowCarSphere.w > 0) {
        // Если луч к солнцу проходит через сферу машины, её тень может
        // двигаться по неподвижной дороге. Исключаем и чтение, и повторное
        // использование этого пикселя на следующем кадре через знак глубины.
        const float3 toCar = shadowCarSphere.xyz - worldPosition;
        const float3 miss = toCar - max(dot(toCar, toLight), 0.0f) * toLight;
        reactive = reactive || dot(miss, miss) <= shadowCarSphere.w * shadowCarSphere.w;
    }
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
    visibility = lerp(1.0f, visibility, shadowStrength);
    const float overcast = saturate(max(wind.w,rain));
    const float twilight = 4*daylight*(1-daylight);
    const float3 ambientLight = DiffuseSky(normal)*(1+.09f*overcast+.06f*twilight);
    visibility *= 1-.12f*overcast;
    float3 lighting;
    float3 ambient;
    const float3 ray = reflect(-viewDirection, normal);
    float gloss = saturate(savedNormal.a-1)*(1-saturate(material.y));
    float transmissionGlass = 1;
    if (leaf) {
        // Тёплый отскок от травы и мягкий переход света на обратную сторону листа.
        ambient = ambientLight * albedo.rgb * float3(1.03f, 1.08f, 0.80f) * saturate(material.z);
        float wrap = saturate((dot(normal, toLight) + 0.4f) / 1.4f);
        const float kTranslucencyStrength = 0.17f;
        float through = pow(saturate(dot(-viewDirection, toLight)), 3.0f)
                      * smoothstep(-.35f, .85f, dot(-normal, toLight));
        lighting = ambient + albedo.rgb * lightColor * lightIntensity * visibility
                 * (wrap / kPi + through * kTranslucencyStrength * float3(1.15f, 1, .62f));
        if (usePbr > 0.5f) {
            // Слабое отражение неба даже при скользящем взгляде.
            float rough = material.y;
            float grazing = pow(1 - saturate(dot(normal, viewDirection)), 5);
            float f = lerp(0.04f, max(1 - rough, 0.04f), grazing);
            lighting += GlossySky(ray, rough) * f * .045f * saturate(material.z);
        }
    } else if (usePbr > 0.5f) {
        lighting = ShadePbr(albedo.rgb, nDotL, saturate(dot(normal, viewDirection)),
                            nDotH, saturate(dot(viewDirection, halfDirection)), visibility, ambientLight,
                            material.x, material.y, ambient);
        [branch]
        if (IsWindow(savedNormal.a)) {
            float rough = clamp(material.y,.05f,.12f);
            float f = FresnelSchlick(saturate(dot(normal,viewDirection)),.04f.xxx).x;
            transmissionGlass = 1-f;
            gloss = 1-rough;
            float3 environment = GlossySky(ray,rough);
            if (probeCapture < .5f) {
                float3 scene = carEnvironment.SampleLevel(environmentSampler,ray,rough*7).rgb;
                environment = lerp(scene,environment,smoothstep(.05f,.55f,ray.y));
                environment = FacadeReflection(worldPosition,normal,ray,rough,environment);
            }
            lighting -= ambient;
            ambient = ambientLight*albedo.rgb*transmissionGlass;
            lighting += ambient + environment*f;
        } else if (savedNormal.a < 1.0f) {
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
        } else {
            // На шероховатых поверхностях скользящий блик ослаблен.
            float rough = saturate(material.y);
            float metal = saturate(material.x);
            float3 f0 = lerp(0.04f.xxx, albedo.rgb, metal);
            float grazing = pow(1-saturate(dot(normal,viewDirection)), 5);
            float3 f = f0 + (max(1-rough,f0)-f0)*grazing;
            float3 diffuse = ambientLight * albedo.rgb * (1-metal) * (1-f);
            lighting += diffuse - ambient + GlossySky(ray,rough) * f * (1-0.45*rough);
            ambient = diffuse;
        }
    } else {
        lighting = ShadeBlinnPhong(albedo.rgb, nDotL, nDotH, visibility, ambientLight,
                                   material.z, max(material.w, 1), ambient);
    }
    float3 highlights;
    float3 local = LocalLight(worldPosition, normal, ray, gloss, viewDirection, highlights)
                 + Headlights(worldPosition, normal);
    [branch]
    if (daylight < .65f && viewDepth < 78 && worldPosition.y < 9 && !leaf && savedNormal.a >= 1)
        local += WindowSpill(uv,float2(width,height),worldPosition,normal,viewDepth);
    float3 color = lighting + albedo.rgb * (albedo.a*transmissionGlass + local) + highlights;
    if (ssaoEnabled > 0) {
        const float contact = CarContact(worldPosition, normal);
        color *= contact;
        ambient *= contact;
    }
    // Здесь остаётся только дымка дальше границы объёмного прохода.
    const float path = max(0, length(toCamera) - kVolumeRange);
    float transmission = 1;
    if (path > 0) {
        float density = RelativeDensity(worldPosition.y + viewDirection.y * path * 0.5);
        transmission = exp2(-path * density * fogDensity);
        color = lerp(FogBackground(-viewDirection), color, transmission);
    }
    output.color = float4(color, 1.0f);
    output.ambient = float4(ambient * transmission, 1.0f);
    return output;
}
