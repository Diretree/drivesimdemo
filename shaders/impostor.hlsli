#include "mesh.hlsli"

struct TreeVertex
{
    float4 position : SV_Position;
    float3 uv : TEXCOORD0;
    float3 current : TEXCOORD1;
    float3 previous : TEXCOORD2;
    nointerpolation float3 n0 : TEXCOORD3;
    nointerpolation float3 n1 : TEXCOORD4;
    nointerpolation float3 n2 : TEXCOORD5;
    nointerpolation float4 tintFade : COLOR0;
    nointerpolation float4 material : MATERIAL0;
    float worldY : TEXCOORD6;
};

Texture2DArray treeColor : register(t100);
Texture2DArray treeNormal : register(t101);
SamplerState treeSampler : register(s0);

float4 SampleTree(TreeVertex input)
{
    float4 color = treeColor.Sample(treeSampler, input.uv);
    // Учитываем потерю покрытия после усреднения прозрачных текселей с листвой.
    float mip = treeColor.CalculateLevelOfDetail(treeSampler, input.uv.xy);
    clip(color.a - lerp(0.46f, 0.19f, saturate(mip / 5)));
    if (input.tintFade.w < 1) TreeTransition(input.position.xy, input.tintFade.w, true);
    return color;
}
