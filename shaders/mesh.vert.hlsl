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

VertexOutput main(VertexInput input, InstanceInput instance)
{
    VertexOutput output;
    const float4x4 world = float4x4(instance.row0, instance.row1, instance.row2, instance.row3);
    const float3x3 worldInvTranspose = float3x3(instance.n0.xyz, instance.n1.xyz, instance.n2.xyz);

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
    output.color = instance.color;
    output.material = instance.material;
    output.surface = instance.surface;
    // Для прямоугольных домов используем единичный куб. Переводим UV стены
    // в тот же масштаб (8 м на повтор), что и у уникальных призм.
    if ((instance.surface.x == 5 || instance.surface.x == 6) && instance.surface.y > 0) {
        float width = abs(input.normal.x) > 0.5f ? length(instance.row2.xyz) : length(instance.row0.xyz);
        output.uv = float2(input.uv.x * width, worldPosition.y) / 8;
    }

    return output;
}
