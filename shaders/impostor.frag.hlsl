#include "impostor.hlsli"

void main(TreeVertex input, float treeBaseY : TEXCOORD15, out float4 albedo : SV_Target0, out float4 normal : SV_Target1,
          out float4 material : SV_Target2, out float reactive : SV_Target3, out float2 velocity : SV_Target4)
{
    float4 color = SampleTree(input);
    // Прозрачный фон чёрный в обеих текстурах: снимаем премультипликацию.
    float4 packed = treeNormal.Sample(treeSampler, input.uv) / color.a;
    float leaves = smoothstep(0.4f, 0.6f, packed.w);
    float3 tint = input.tintFade.rgb * LeafBrightness(input.worldY);
    float crown = smoothstep(2.0f, 9.0f, input.worldY - treeBaseY);
    tint *= lerp(0.65f, 1.0f, crown);
    float ao = saturate(color.b / color.a);
    color.b = lerp(color.b, color.g, leaves);
    albedo = float4(lerp(1, tint, leaves) * color.rgb / color.a, 0);
    float3 n = packed.xyz * 2 - 1;
    normal = float4(normalize(mul(n, float3x3(input.n0, input.n1, input.n2))), 1);
    // Нулевой w отмечает только листья, а не кору в том же атласе.
    material = leaves >= 0.5f ? float4(0, 0.84f, ao, 0)
                              : float4(input.material.xyz, max(input.material.w, 1));
    reactive = 1;
    velocity = input.previous.z > 0 ? (input.current.xy/input.current.z -
        input.previous.xy/input.previous.z) * float2(0.5f, -0.5f) : 0;
}
