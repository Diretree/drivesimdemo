// Вершинный шейдер мешей сцены.
//
// Трансформирует вершины цепочкой local -> world -> clip и передаёт
// растеризатору мировую позицию, нормаль и UV для пиксельного шейдера.
//
// ВАЖНО про порядок умножения (классическая ошибка №1 в DX11):
// HLSL и DirectXMath используют строковую конвенцию — вектор умножается
// СЛЕВА: mul(vector, matrix). Поэтому цепочка трансформаций пишется
// слева направо: поз * world * view * proj. (В «матричной» традиции
// колумн-векторов то же самое записывают как P * V * M * p.)
//
// ВАЖНО про упаковку матриц (классическая ошибка №2 в DX11):
// DirectXMath хранит матрицы ROW-MAJOR (строки идут подряд в памяти), а HLSL
// по умолчанию пакует cbuffer-матрицы в COLUMN-major (каждый регистр =
// столбец). Без согласования шейдер читает строки как столбцы, т.е. видит
// ТРАНСПОНИРОВАННУЮ матрицу, и mul(v, M) вычисляет v*M^T — геометрия
// схлопывается или полностью клипается. Альтернативы: транспонировать
// матрицы на CPU (XMMatrixTranspose) либо объявить упаковку в шейдере.
// Этот проект использует row-vector конвенцию DirectXMath, поэтому согласуем
// упаковку здесь — #pragma pack_matrix(row_major) и транспонировать не нужно.

#include "mesh.hlsli"

// Вход вершины. Соответствие C++-структуре MeshVertex и D3D11_INPUT_ELEMENT_DESC
// в Game.cpp: POSITION (offset 0), NORMAL (offset 12), TEXCOORD (offset 24).
// Отличие от M1: позиция — float3 с семантикой POSITION (не float4 SV_Position!):
// вершины хранятся в локальном пространстве объекта, а не в клип-пространстве.
struct VertexInput
{
    float3 position : POSITION;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD;
};

VertexOutput main(VertexInput input)
{
    VertexOutput output;

    // Цепочка local -> world -> clip. Строковая конвенция: mul(vector,
    // matrix), слева направо (поз * world * viewProj). Благодаря
    // pack_matrix(row_major) матрицы из cbuffer читаются корректно —
    // транспонировать их на CPU не нужно.
    const float4 pos = float4(input.position, 1.0f);
    const float4 worldPosition = mul(pos, world);
    output.position = mul(worldPosition, viewProj);
    output.worldPosition = worldPosition.xyz;

    // Обратный масштаб сохраняет перпендикулярность нормали касательным.
    // Нормализуем в PS после интерполяции, перенос на нормаль не влияет.
    output.normal = mul(input.normal, (float3x3)worldInvTranspose);
    output.uv = input.uv;

    return output;
}
