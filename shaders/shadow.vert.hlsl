// Те же экземпляры, но viewProj содержит матрицу солнца.
#include "mesh.hlsli"

float4 main(VertexInput input, InstanceInput instance, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = input.uv;
    return mul(TransformPosition(input, instance), viewProj);
}
