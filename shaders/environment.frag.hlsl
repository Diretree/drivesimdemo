// В отражении достаточно одного прохода без G-buffer, теней и постобработки.
#include "surface.hlsli"

float4 main(VertexOutput input) : SV_Target
{
    const SurfaceData surface = ReadSurface(input);
    const float3 n = surface.normal.xyz;
    const float3 sun = sunColor * (sunIntensity * saturate(dot(n, toSun)) / 3.141593f);
    const float3 ambient = skyAmbient * (0.75f + 0.4f * n.y);
    return float4(surface.albedo.rgb * (ambient + sun + surface.albedo.a), 1);
}
