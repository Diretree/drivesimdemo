// В отражении достаточно одного прохода без G-buffer, теней и постобработки.
#include "surface.hlsli"

float4 main(VertexOutput input) : SV_Target
{
    const SurfaceData surface = ReadSurface(input);
    const float3 n = surface.normal.xyz;
    const float transmission = input.surface.x == 23 ? 0.53f * saturate(-dot(n, toLight)) : 0;
    const float3 directLight = lightColor * (lightIntensity * (saturate(dot(n, toLight)) + transmission) / 3.141593f);
    const float3 ambient = skyAmbient * ambientScale * (0.75f + 0.4f * n.y);
    return float4(surface.albedo.rgb * (ambient + directLight + surface.albedo.a), 1);
}
