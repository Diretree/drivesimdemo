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

VertexOutput main(VertexInput input, InstanceInput instance, out float treeBaseY : TEXCOORD15)
{
    VertexOutput output;
    treeBaseY = instance.row3.y;
    const float3x3 worldInvTranspose = float3x3(instance.n0.xyz, instance.n1.xyz, instance.n2.xyz);

    // Цепочка local -> world -> clip. Строковая конвенция: mul(vector,
    // matrix), слева направо (поз * world * viewProj). Благодаря
    // pack_matrix(row_major) матрицы из cbuffer читаются корректно —
    // транспонировать их на CPU не нужно.
    float4 weights = DecodeTree(input, instance.surface.x);
    output.canopy = weights.a >= 0 ? weights.br : float2(1, .5f);
    const float4 worldPosition = TransformPosition(input, instance, weights);
    output.position = mul(worldPosition, viewProj);
    const float4x4 prevWorld = float4x4(instance.prevRow0, instance.prevRow1,
                                       instance.prevRow2, instance.prevRow3);
    const float4 prevPos = TransformPosition(input, prevWorld, instance.surface.x, prevWind.xy, weights);
    output.currClipXYW = mul(worldPosition, currViewProjNoJitter).xyw;
    output.prevClipXYW = mul(prevPos, prevViewProjNoJitter).xyw;
    output.worldPosition = worldPosition.xyz;

    // Обратный масштаб сохраняет перпендикулярность нормали касательным.
    // Нормализуем в PS после интерполяции, перенос на нормаль не влияет.
    output.normal = mul(input.normal, (float3x3)worldInvTranspose);
    output.uv = input.uv;
    output.color = instance.color;
    output.material = instance.material;
    output.surface = instance.surface;
    if (instance.surface.x == 20) output.surface.y = input.normal.z < -0.5f ? 1 : 0;
    // Для прямоугольных домов используем единичный куб. Переводим UV стены
    // в тот же масштаб (8 м на повтор), что и у уникальных призм.
    bool facade = instance.surface.x == 5 || instance.surface.x == 6 || instance.surface.x == 29 ||
                  instance.surface.x == 30 ||
                  (instance.surface.x >= 15 && instance.surface.x <= 17);
    if (facade && instance.surface.y > 0) {
        float width = abs(input.normal.x) > 0.5f ? length(instance.row2.xyz) : length(instance.row0.xyz);
        // Число целых оконных модулей совпадает с FacadeBays в C++.
        float bays = max(1, floor(width / 3.2f + 0.5f));
        output.uv = float2(input.uv.x * bays * 3.2f, worldPosition.y) / 8;
    }

    return output;
}
