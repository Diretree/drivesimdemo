// Общая раскладка VS и PS. См. FrameConstants и ObjectConstants в Game.h.
#pragma pack_matrix(row_major)

static const uint kCascadeCount = 3;

cbuffer PerFrame : register(b0)
{
    float4x4 viewProj;
    float3 cameraPosition;
    float debugMode;
    float3 toSun;          // единичный вектор от поверхности к солнцу
    float sunIntensity;
    float3 sunColor;
    float usePbr;
    float4x4 lightViewProj[kCascadeCount];
    float3 cascadeEnds;
    float shadowTexel; // шаг в UV, ноль отключает тени
    float4x4 invViewProj;
    float3 skyAmbient;
    float daylight;
    float cloudsEnabled;
    float useAces;
    float bloomEnabled;
    float fxaaEnabled;
    float ssaoEnabled;
    float3 ssaoPadding;
};

cbuffer PerObject : register(b1)
{
    float4x4 world;
    float4x4 worldInvTranspose;
    float4 baseColor;
    float specularStrength;
    float shininess;
    float metallic;
    float roughness;
    float4 surfaceParams;
};

// Растеризатор интерполирует мировую позицию, нормаль и UV для каждого пикселя.
struct VertexOutput
{
    float4 position      : SV_Position;
    float3 normal        : NORMAL;
    float2 uv            : TEXCOORD0;
    float3 worldPosition : TEXCOORD1;
};
