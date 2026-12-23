// Первый шаг M3: окружающий и направленный диффузный свет.
// Константы совпадают с FrameConstants и b0 вершинного шейдера.
#pragma pack_matrix(row_major)
Texture2D albedoTexture : register(t0);
SamplerState albedoSampler : register(s0);
cbuffer PerFrame : register(b0)
{
    float4x4 viewProj;
    float debugMode;
    float3 debugPadding;
};

// Вход — вершина, интерполированная растеризатором (семантики должны
// совпадать с выходом mesh.vert.hlsl).
struct VertexOutput
{
    float4 position : SV_Position;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD;
    float4 color    : COLOR;
};

// SV_Target — выход в render target (backbuffer swap chain'а).
float4 main(VertexOutput input) : SV_Target
{
    // Интерполяция меняет длину нормали, поэтому нормализуем её на пиксель.
    const float3 normal = normalize(input.normal);
    if (debugMode > 0.5f) {
        return float4(normal * 0.5f + 0.5f, 1.0f);
    }

    // Вектор направлен от поверхности к солнцу; солнце пока белое.
    const float3 toLight = normalize(float3(-0.4f, 1.0f, -0.6f));
    const float ambient = 0.2f; // упрощённый окружающий свет
    const float diffuse = 0.8f * saturate(dot(normal, toLight));
    const float4 albedo = albedoTexture.Sample(albedoSampler, input.uv) * input.color;
    return float4(albedo.rgb * (ambient + diffuse), albedo.a);
}
