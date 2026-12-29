// Общая раскладка VS и PS. См. FrameConstants и InstanceData в Game.h.
#pragma pack_matrix(row_major)

static const uint kCascadeCount = 4;

cbuffer PerFrame : register(b0)
{
    float4x4 viewProj;
    float3 cameraPosition;
    float debugMode;
    float3 toSun;          // единичный вектор от поверхности к солнцу
    float lightIntensity;
    float3 lightColor;
    float usePbr;
    float4x4 lightViewProj[kCascadeCount];
    float4 cascadeEnds;
    float4 blendStarts;
    float4 worldTexels;
    float shadowTexel; // шаг в UV, ноль отключает тени
    float pcfRadius;
    float contactLength;
    float contactThickness;
    float4x4 invViewProj;
    float3 skyAmbient;
    float daylight;
    float cloudsEnabled;
    float useAces;
    float bloomEnabled;
    float aaMode; // 0 — выкл., 1 — FXAA, 2 — TAA с CAS
    float ssaoEnabled;
    float wetRoad;
    float rain;
    float rainTime;
    float4 wind;
    float3 toLight;
    float shadowStrength;
    float3 fogColor;
    float fogDensity;
    float lampPower;
    float ambientScale;
    float lunar;
    float probeCapture;
    float fogHalfHeight, mieG, shaftStrength, bloomStrength;
    float manualEV, minEV, maxEV, autoExposure;
    float lightRate, darkRate, exposureDt, resetExposure;
    uint pixelCount;
    float bloomThreshold;
    float treeDitherFrame, exposurePadding;
    float4x4 currViewProjNoJitter;
    float4x4 prevViewProjNoJitter;
    float4 prevWind;
};

// Оба VS используют один input layout. Даже если для тени достаточно
// позиции, NORMAL и TEXCOORD сохраняют номера входных регистров WORLD0..3.
struct VertexInput
{
    float3 position : POSITION;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD;
};

struct InstanceInput
{
    float4 row0 : WORLD0;
    float4 row1 : WORLD1;
    float4 row2 : WORLD2;
    float4 row3 : WORLD3;
    float4 n0 : NORMALROW0;
    float4 n1 : NORMALROW1;
    float4 n2 : NORMALROW2;
    float4 color : COLOR0;
    float4 material : MATERIAL0;
    float4 surface : SURFACE0;
    float4 prevRow0 : PREVWORLD0;
    float4 prevRow1 : PREVWORLD1;
    float4 prevRow2 : PREVWORLD2;
    float4 prevRow3 : PREVWORLD3;
};

// DSM1: в каждом float хранится три байта. Распаковываем до интерполяции.
float4 DecodeTree(inout VertexInput vertex, float surfaceId)
{
    if (surfaceId < 22 || surfaceId > 24 || vertex.uv.x > -1)
        return float4(0, 0, 1, -1);
    uint2 bits = uint2(-vertex.uv.x - 1, vertex.uv.y);
    vertex.uv = float2(bits & 255u) / 255.0f;
    if (surfaceId != 23) vertex.uv.y *= 32;
    return float4((bits.x >> 8) & 255u, bits.x >> 16,
                  (bits.y >> 8) & 255u, bits.y >> 16) / 255.0f;
}

float3 BranchTint(float phase)
{
    return 1 + (phase - 0.5f)*float3(.24f, .06f, -.18f);
}

float4 TransformPosition(VertexInput vertex, float4x4 world, float surfaceId, float2 windParams,
                         float4 weights)
{
    float4 p = mul(float4(vertex.position, 1.0f), world);
    if (surfaceId >= 22 && surfaceId <= 25) {
        float phase = dot(world[3].xz, float2(0.13f, 0.07f));
        float gust = 0.65f + 0.35f * sin(3 * windParams.x - phase);
        float bend = smoothstep(1, 17, p.y) * 0.30f * sin(9 * windParams.x - phase);
        if (weights.a >= 0) {
            float t = windParams.x;
            bend = weights.a * .32f * sin(9*t - phase);
            float branch = 6.283185f * weights.r - phase;
            float flex = smoothstep(.45f, 2.2f, length(vertex.position.xz));
            if (weights.r >= 0) bend += .105f * flex * sin(19*t + branch);
            if (surfaceId == 23) {
                float ripple = sin(57*t + branch + dot(vertex.position, float3(2, 4, 1)));
                p.xyz += normalize(mul(vertex.normal, (float3x3)world)) *
                         (.032f * windParams.y * gust * weights.g * ripple);
            }
        } else if (surfaceId == 23)
            bend += 0.065f * vertex.uv.y * sin(43 * windParams.x + p.x + 2 * p.y);
        if (surfaceId == 25)
            bend = 0.058f * vertex.uv.y * sin(21 * windParams.x - phase + p.z);
        p.xz += float2(1, 0.46f) * (windParams.y * gust * bend);
    }
    return p;
}

float4 TransformPosition(VertexInput vertex, InstanceInput instance, float4 weights)
{
    const float4x4 world = float4x4(instance.row0, instance.row1, instance.row2, instance.row3);
    return TransformPosition(vertex, world, instance.surface.x, wind.xy, weights);
}

// В тенях фаза равна нулю: карта не должна мерцать при неподвижном солнце.
void TreeTransition(float2 pixel, float fade, bool incoming)
{
    float2 p = floor(pixel) + 5.588238f * treeDitherFrame;
    float noise = frac(52.9829189f * frac(dot(p, float2(0.06711056f, 0.00583715f))));
    if ((noise < fade) != incoming) discard;
}

float LeafBrightness(float worldY)
{
    return 0.68f + 0.64f * smoothstep(3, 15, worldY);
}

// Одинаковое отсечение прозрачных пикселей у листьев и их теней.
void CutSprig(float alpha, float cutoff)
{
    // Учитываем и полностью непрозрачные участки: ближние листья уходят
    // постепенно по мере уменьшения их площади на экране.
    clip(alpha - cutoff);
}

// Растеризатор интерполирует мировую позицию, нормаль и UV для каждого пикселя.
struct VertexOutput
{
    float4 position      : SV_Position;
    float3 normal        : NORMAL;
    float2 uv            : TEXCOORD0;
    float3 worldPosition : TEXCOORD1;
    float3 currClipXYW   : TEXCOORD2;
    float3 prevClipXYW   : TEXCOORD3;
    float2 canopy        : TEXCOORD4; // AO и фаза ветви
    nointerpolation float4 color : COLOR0;
    nointerpolation float4 material : MATERIAL0;
    nointerpolation float4 surface : SURFACE0;
};
