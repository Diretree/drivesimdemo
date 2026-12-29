#include "mesh.hlsli"
Texture2D source : register(t0);
SamplerState filtering : register(s0);

void main(VertexOutput input, out float4 albedo : SV_Target0, out float4 normalDepth : SV_Target1)
{
    float4 texel = source.Sample(filtering, input.uv);
    if (input.surface.x == 23) {
        CutSprig(texel.a, 0.43f);
        texel.rgb *= 0.68f + 0.64f * smoothstep(3, 15, input.worldPosition.y * 0.72f);
    } else if (input.surface.x == 22) {
        texel.rgb += float3(0.55f, 0.54f, 0.48f) * (1 - smoothstep(1.05f, 1.15f, input.worldPosition.y * 0.72f));
    }
    albedo = float4(texel.rgb, 1);
    normalDepth = float4(normalize(input.normal)*0.5f + 0.5f, input.position.z);
}
