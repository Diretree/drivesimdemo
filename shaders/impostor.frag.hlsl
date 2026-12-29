#include "impostor.hlsli"

void main(TreeVertex input, out float4 albedo : SV_Target0, out float4 normal : SV_Target1,
          out float4 material : SV_Target2, out float reactive : SV_Target3, out float2 velocity : SV_Target4)
{
    float4 color = SampleTree(input);
    // Прозрачный фон чёрный в обеих текстурах: снимаем премультипликацию.
    float4 packed = treeNormal.Sample(treeSampler, input.uv) / color.a;
    float leaves = smoothstep(0.4f, 0.6f, packed.w);
    float3 tint = input.tintFade.rgb * LeafBrightness(input.worldY);
    albedo = float4(lerp(1, tint, leaves) * color.rgb / color.a, 0);
    float3 n = packed.xyz * 2 - 1;
    normal = float4(normalize(mul(n, float3x3(input.n0, input.n1, input.n2))), 1);
    material = float4(input.material.xyz, 0);
    reactive = 1;
    velocity = input.previous.z > 0 ? (input.current.xy/input.current.z -
        input.previous.xy/input.previous.z) * float2(0.5f, -0.5f) : 0;
}
