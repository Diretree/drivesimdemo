// Тот же b0/b1, но viewProj содержит матрицу солнца.
#include "mesh.hlsli"

float4 main(float3 position : POSITION) : SV_Position
{
    return mul(mul(float4(position, 1.0f), world), viewProj);
}
