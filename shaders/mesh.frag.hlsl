// Геометрический проход: сохраняем материал и нормаль без вычисления света.
#include "mesh.hlsli"

Texture2D albedoTexture : register(t0);
SamplerState albedoSampler : register(s0);

struct FragmentOutput
{
    float4 albedo : SV_Target0;
    float4 normal : SV_Target1;
    float4 material : SV_Target2;
};

FragmentOutput main(VertexOutput input)
{
    FragmentOutput output;
    output.albedo = albedoTexture.Sample(albedoSampler, input.uv) * baseColor;
    // Альфа 1 отличает видимую поверхность от очищенного фона.
    output.normal = float4(normalize(input.normal), 1.0f);
    output.material = float4(metallic, roughness, specularStrength, shininess);
    return output;
}
