#include "atmosphere.hlsli"

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    float r = lerp(kEarth, kTop, uv.y*uv.y);
    float mu = lerp(Horizon(r), 1, uv.x*uv.x);
    float ds = PathLength(r, mu) / 64;
    float3 opticalDepth = 0;
    [loop]
    for (int i = 0; i < 64; ++i) {
        float t = (i+0.5)*ds;
        float h = sqrt(r*r + t*(t + 2*r*mu)) - kEarth;
        float3 betaR;
        float betaM;
        opticalDepth += Medium(max(0,h), betaR, betaM) * ds;
    }
    return float4(exp(-opticalDepth), 1);
}
