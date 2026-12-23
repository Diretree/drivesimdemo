// M3: ambient + diffuse + specular по модели Blinn–Phong.
// Константы совпадают с буферами вершинного шейдера и Game.h.
#pragma pack_matrix(row_major)
Texture2D albedoTexture : register(t0);
SamplerState albedoSampler : register(s0);
cbuffer PerFrame : register(b0)
{
    float4x4 viewProj;
    float3 cameraPosition;
    float debugMode;
};
cbuffer PerObject : register(b1)
{
    float4x4 world;
    float4 baseColor;
    float specularStrength;
    float shininess;
    float2 objectPadding;
};

// Вход — вершина, интерполированная растеризатором (семантики должны
// совпадать с выходом mesh.vert.hlsl).
struct VertexOutput
{
    float4 position : SV_Position;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD;
    float4 color    : COLOR;
    float3 worldPosition : TEXCOORD1;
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
    const float nDotL = saturate(dot(normal, toLight));
    const float diffuse = 0.8f * nDotL;
    const float4 albedo = albedoTexture.Sample(albedoSampler, input.uv) * input.color;

    // H — половинный вектор между направлением на свет и на камеру.
    // Защита от нулевой длины нужна, если векторы противоположны или камера
    // находится точно в точке поверхности.
    const float3 toCamera = cameraPosition - input.worldPosition;
    const float3 viewDirection = toCamera * rsqrt(max(dot(toCamera, toCamera), 1e-8f));
    const float3 halfway = toLight + viewDirection;
    const float3 halfDirection = halfway * rsqrt(max(dot(halfway, halfway), 1e-8f));
    const float specular = (nDotL > 0.0f)
        ? specularStrength * pow(saturate(dot(normal, halfDirection)), shininess)
        : 0.0f;
    return float4(albedo.rgb * (ambient + diffuse) + specular.xxx, albedo.a);
}
