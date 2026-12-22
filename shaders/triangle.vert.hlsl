// Вершинный шейдер градиентного треугольника (M1).
//
// Задача: трансформировать вершину матрицей MVP и передать цвет
// растеризатору — он интерполирует его по площади треугольника.

// Per-frame константы (регистр b0). Размер должен совпадать с
// ConstantBuffer на стороне C++: float4x4 = 64 байта, выравнивание 16.
cbuffer PerFrame : register(b0)
{
    float4x4 viewProj; // MVP-матрица (на M1 == модельная матрица вращения)
};

// Вход вершины — соответствие C++-структуре Vertex и InputLayout.
struct VertexInput
{
    float4 position : SV_Position; // семантика позиции (вход в clip-space)
    float3 color    : COLOR;       // цвет вершины для градиента
};

struct VertexOutput
{
    float4 position : SV_Position;
    float3 color    : COLOR;
};

VertexOutput main(VertexInput input)
{
    VertexOutput output;

    // Трансформация в клип-пространство. mul(M, v) — умножение матрицы
    // на вектор-столбец; XMMATRIX из DirectXMath передаётся в HLSL как есть
    // (раскладка в памяти совместима).
    output.position = mul(viewProj, input.position);
    output.color = input.color;
    return output;
}