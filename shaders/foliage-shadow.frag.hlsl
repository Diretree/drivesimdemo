#include "mesh.hlsli"
Texture2D sprig : register(t0);
SamplerState filtering : register(s0);

void main(float2 uv : TEXCOORD0)
{
    CutSprig(sprig.Sample(filtering, uv).a);
}
