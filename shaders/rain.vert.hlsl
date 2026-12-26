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
    // Решётка 32×16×32 м движется вместе с ветром. За 32 с смещения
    // кратны её размерам, поэтому счётчик можно бесшовно обнулить.
    const float3 span = float3(32, 16, 32);
    const float3 offset = float3(1, -10, 0) * rainTime;
    const float3 delta = (frac(seed + (offset - cameraPosition) / span + 0.5f) - 0.5f) * span;
    const float distance = length(delta);
    const float3 right = float3(delta.z, 0, -delta.x) * rsqrt(max(dot(delta.xz, delta.xz), 0.001f));
    Drop drop;
    drop.uv = float2(vertex & 1, vertex >> 1);
    const float3 streak = float3(0.014f, -0.14f, 0) * (0.65f + seed.y);
    const float3 world = cameraPosition + delta + streak * drop.uv.y
                       + right * (drop.uv.x - 0.5f) * (0.004f + 0.002f * distance);
    drop.position = mul(float4(world, 1), viewProj);
    drop.opacity = smoothstep(0.5f, 2, distance) * (1 - smoothstep(7, 16, distance))
                 * (1 - smoothstep(6, 8, abs(delta.y))) * (0.18f + 0.24f * seed.x);
    return drop;
}
