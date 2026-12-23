// Пиксельный шейдер мешей сцены (M2).
//
// Текстур и освещения ещё нет (M3) — шейдер просто выдаёт цвет,
// который вершинный шейдер вычислил для каждой вершины (базовый цвет
// объекта или режим визуализации нормалей). Растеризатор интерполировал
// его по площади треугольника.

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
    // normal и uv пока не используются — они «придутся» в M3
    // (освещение по нормалям, выборка текстур по UV).
    return input.color;
}