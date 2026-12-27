#include "mesh.hlsli"
Texture2D sprig : register(t0);
SamplerState filtering : register(s0);

void main(float3 uvFade : TEXCOORD0)
{
    CutSprig(sprig.Sample(filtering, uvFade.xy).a, uvFade.z);
}
