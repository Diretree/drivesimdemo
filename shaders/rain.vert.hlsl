#include "mesh.hlsli"

// Каждая капля — узкая полоса из четырёх вершин. Вычисляем её положение
// по номеру экземпляра и времени, без обновления буферов частиц с CPU.
struct Drop
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float opacity : TEXCOORD1;
};

Drop main(uint vertex : SV_VertexID, uint id : SV_InstanceID)
{
    uint3 bits = id * uint3(1597334677u, 3812015801u, 2798796415u);
    bits = (bits ^ (bits >> 16)) * 2246822519u;
    const float3 seed = (bits >> 8) / 16777216.0f;
    // За 32 с капля проходит 20 высот решётки. Горизонтальный снос
    // следует накопленному переносу облаков, без скачков при смене ветра.
    const float3 span = float3(32, 16, 32);
    const float3 drift = float3(1, 0, 0.46f) * 0.16f;
    const float3 offset = drift * wind.z + float3(0, -10 * rainTime, 0);
    const float3 delta = (frac(seed + (offset - cameraPosition) / span + 0.5f) - 0.5f) * span;
    const float distance = length(delta);
    const float3 right = float3(delta.z, 0, -delta.x) * rsqrt(max(dot(delta.xz, delta.xz), 0.001f));
    Drop drop;
    drop.uv = float2(vertex & 1, vertex >> 1);
    const float3 velocity = drift * (7.5f * wind.y) + float3(0, -10, 0);
    const float3 streak = velocity * (0.014f * (0.65f + seed.y));
    const float3 world = cameraPosition + delta + streak * drop.uv.y
                       + right * (drop.uv.x - 0.5f) * (0.004f + 0.002f * distance);
    drop.position = mul(float4(world, 1), viewProj);
    drop.opacity = smoothstep(0.5f, 2, distance) * (1 - smoothstep(7, 16, distance))
                 * (1 - smoothstep(6, 8, abs(delta.y))) * (0.18f + 0.24f * seed.x);
    // Свой порог у каждой капли: морось реже ливня.
    const float threshold = frac(dot(seed, float3(13, 37, 71)));
    drop.opacity *= smoothstep(0, 0.08f, rain - 0.92f * threshold);
    return drop;
}
