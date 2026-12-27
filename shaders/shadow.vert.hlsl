// Те же экземпляры, но viewProj содержит матрицу солнца.
#include "mesh.hlsli"

float4 main(VertexInput input, InstanceInput instance, out float3 uvFade : TEXCOORD0) : SV_Position
{
    uvFade = float3(input.uv, instance.surface.z);
    return mul(TransformPosition(input, instance), viewProj);
}
