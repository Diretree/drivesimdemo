// Те же экземпляры, но viewProj содержит матрицу солнца.
#include "mesh.hlsli"

float4 main(float3 position : POSITION, InstanceInput instance) : SV_Position
{
    const float4x4 world = float4x4(instance.row0, instance.row1, instance.row2, instance.row3);
    return mul(mul(float4(position, 1.0f), world), viewProj);
}
