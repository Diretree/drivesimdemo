#include "mesh.hlsli"
Texture2D source : register(t0);
SamplerState filtering : register(s0);

void main(VertexOutput input, out float4 albedo : SV_Target0, out float4 normalDepth : SV_Target1)
{
    float4 texel = source.Sample(filtering, input.uv);
    if (input.surface.x == 23) {
        CutSprig(texel.a, 0.34f); // Порог LOD2 в середине перехода (225 м).
        texel.rgb *= BranchTint(input.canopy.y);
        texel.b = input.canopy.x; // У веточки монохромная основа, B свободен для AO.
    } else if (input.surface.x == 22) {
        texel.rgb += float3(0.55f, 0.54f, 0.48f) * (1 - smoothstep(1.05f, 1.15f, input.worldPosition.y * 0.72f));
    }
    albedo = float4(texel.rgb, 1);
    // Старший бит глубины отличает листву от коры без третьего атласа.
    float depth = (input.position.z + (input.surface.x == 23 ? 1 : 0)) * 0.5f;
    normalDepth = float4(normalize(input.normal)*0.5f + 0.5f, depth);
}
