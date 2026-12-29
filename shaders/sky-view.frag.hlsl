#include "mesh.hlsli"
#include "atmosphere.hlsli"

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    float r = kEarth + clamp(cameraPosition.y * 0.001, 0.001, 99);
    // Симметрия относительно солнечного меридиана. Больше проб у горизонта.
    float phi = uv.x*kPi;
    float y = uv.y*uv.y;
    float2 xz = float2(cos(phi),sin(phi))*sqrt(1-y*y);
    float3 sun = float3(length(toSun.xz), toSun.y, 0);
    float3 feedback;
    float3 sky = Integrate(r, float3(xz.x,y,xz.y), sun, false, feedback);
    // Масштаб солнечного спектра в единицах существующей HDR-сцены.
    return float4(sky * 7.5, 1);
}
