// Те же экземпляры, но viewProj содержит матрицу солнца.
#include "mesh.hlsli"

float4 main(VertexInput input, InstanceInput instance, out float4 uvFade : TEXCOORD0) : SV_Position
{
    float4 weights = DecodeTree(input, instance.surface.x);
    uvFade = float4(input.uv, instance.surface.x == 23 ? instance.surface.z : -1, instance.surface.w);
    return mul(TransformPosition(input, instance, weights), viewProj);
}
