// Те же экземпляры, но viewProj содержит матрицу солнца.
#include "mesh.hlsli"

float4 main(VertexInput input, InstanceInput instance) : SV_Position
{
    return mul(TransformPosition(input, instance), viewProj);
}
