#include "mesh.hlsli"
Texture2D sprig : register(t0);
SamplerState filtering : register(s0);

void main(float4 position : SV_Position, float4 uvFade : TEXCOORD0)
{
    if (uvFade.w > 0) TreeTransition(position.xy, uvFade.w, false);
    if (uvFade.z >= 0) CutSprig(sprig.Sample(filtering, uvFade.xy).a, uvFade.z);
}
