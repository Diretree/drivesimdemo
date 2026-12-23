// Вершинный шейдер мешей сцены (M2).
//
// Трансформирует вершины цепочкой local -> world -> clip и передаёт
// растеризатору нормаль, UV и цвет для пиксельного шейдера.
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

#pragma pack_matrix(row_major)

// Per-frame константы (регистр b0). Раскладка в памяти обязана совпадать
// со структурой FrameConstants в Game.h:
//   viewProj   — 64 байта (offset 0),
//   debugMode  — 4 байта  (offset 64),
//   padding    — 12 байт  (HLSL выравнивает cbuffer по 16 байтам: 68 -> 80).
cbuffer PerFrame : register(b0)
{
    float4x4 viewProj;   // V * P, объединённая матрица (считается на CPU)
    float debugMode;     // 0 — базовый цвет, 1 — визуализация нормалей (F2)
    float3 debugPadding; // добивка до кратности 16
};

// Per-object константы (регистр b1): меняются для каждого меша.
// Раскладка = ObjectConstants в Game.h: 64 + 16 = 80 байт (уже кратно 16).
cbuffer PerObject : register(b1)
{
    float4x4 world;    // локальное пространство объекта -> мир
    float4 baseColor;  // базовый цвет объекта (освещения в M2 ещё нет)
};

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

// Выход -> вход пиксельного шейдера. Растеризатор интерполирует normal/uv/color
// по площади треугольника (perspective-correct — сам GPU).
struct VertexOutput
{
    float4 position : SV_Position; // уже клип-пространство (w != 0!)
    float3 normal   : NORMAL;      // в МИРОВЫХ координатах
    float2 uv       : TEXCOORD;
    float4 color    : COLOR;
};

VertexOutput main(VertexInput input)
{
    VertexOutput output;

    // Цепочка local -> world -> clip. Строковая конвенция: mul(vector,
    // matrix), слева направо (поз * world * viewProj). Благодаря
    // pack_matrix(row_major) матрицы из cbuffer читаются корректно —
    // транспонировать их на CPU не нужно.
    const float4 pos = float4(input.position, 1.0f);
    output.position = mul(mul(pos, world), viewProj);

    // Нормаль трансформируется 3×3-частью world-матрицы (перевод в мир).
    // ВНИМАНИЕ: корректно только при равномерном масштабе. При неравномерном
    // масштабе нужна матрица, обратная транспонированной (worldInvTranspose) —
    // добавим в M3/M4, когда появится масштабирование и нормал-маппинг.
    output.normal = normalize(mul(input.normal, (float3x3)world));

    output.uv = input.uv;

    // Отладочный режим (F2): нормаль как цвет — каждый face получает свой
    // оттенок, видно ориентацию нормалей и корректность culling'а.
    // Нормаль в [-1,1] -> цвет в [0,1]: remap x*0.5+0.5.
    output.color = (debugMode > 0.5f)
        ? float4(output.normal * 0.5f + 0.5f, 1.0f)
        : baseColor;

    return output;
}