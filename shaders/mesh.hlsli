// Общая раскладка VS и PS. См. FrameConstants и InstanceData в Game.h.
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
};

// Растеризатор интерполирует мировую позицию, нормаль и UV для каждого пикселя.
struct VertexOutput
{
    float4 position      : SV_Position;
    float3 normal        : NORMAL;
    float2 uv            : TEXCOORD0;
    float3 worldPosition : TEXCOORD1;
    nointerpolation float4 color : COLOR0;
    nointerpolation float4 material : MATERIAL0;
    nointerpolation float4 surface : SURFACE0;
};
