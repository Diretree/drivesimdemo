// В отражении достаточно одного прохода без G-buffer, теней и постобработки.
#include "surface.hlsli"
#include "sky.hlsli"
#include "street-lights.hlsli"

float4 main(VertexOutput input) : SV_Target
{
    const SurfaceData surface = ReadSurface(input);
    const float3 n = surface.normal.xyz;
    const float transmission = input.surface.x == 23 ? 0.53f * saturate(-dot(n, toLight)) : 0;
    const float3 directLight = lightColor * (lightIntensity * (saturate(dot(n, toLight)) + transmission) / 3.141593f);
    const float3 ambient = DiffuseSky(n);
    float street = 0;
    if (lampPower > 0) {
        [unroll]
        for (int i = 0; i < 8; ++i) {
            float3 delta = lamps[i].xyz - input.worldPosition;
            float d2 = max(dot(delta,delta),1);
            float3 direction = delta * rsqrt(d2);
            street += LampStrength(i,direction,d2) * saturate(dot(n,direction));
        }
    }
    return float4(surface.albedo.rgb * (ambient + directLight + street*kLampColor + surface.albedo.a), 1);
}
