#include "atmosphere.hlsli"

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    float r = lerp(kEarth, kTop, uv.y*uv.y);
    float mu = 2*uv.x-1;
    float3 sun = float3(sqrt(1-mu*mu), mu, 0);
    float3 first = 0, ratio = 0;
    // Равномерная сетка Фибоначчи на сфере.
    const int count = 64;
    [loop]
    for (int i = 0; i < count; ++i) {
        float y = (2*i+1.0)/count - 1;
        float phi = i * 2.39996323;
        float2 xz = float2(cos(phi), sin(phi))*sqrt(1-y*y);
        float3 feedback;
        first += Integrate(r, float3(xz.x,y,xz.y), sun, true, feedback);
        ratio += feedback;
    }
    return float4(first / max(count-ratio, 0.001), 1);
}
