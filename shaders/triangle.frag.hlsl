// Пиксельный шейдер градиентного треугольника (M1).
//
// Самая простая роль pixel-шейдера: взять интерполированный вершинным
// шейдером цвет и записать его в render target.

struct VertexOutput
{
    float4 position : SV_Position;
    float3 color    : COLOR;
};

// SV_Target — семантика выхода в render target (backbuffer swap chain'а).
float4 main(VertexOutput input) : SV_Target
{
    return float4(input.color, 1.0);
}