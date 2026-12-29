#include "mesh.hlsli"
#include "sky.hlsli"
#include "volume.hlsli"

Texture2D<float4> volume : register(t3);
Texture2D<float> depthBuffer : register(t5);

struct Output
{
    float4 hdr : SV_Target0;
    float4 ambient : SV_Target1;
};

float4 Unproject(int2 pixel, float2 size)
{
    float z = depthBuffer.Load(int3(pixel,0));
    float2 ndc = (pixel+0.5)/size*float2(2,-2) + float2(-1,1);
    return mul(float4(ndc,z,1),invViewProj);
}

Output main(float4 position : SV_Position)
{
    uint width, height;
    depthBuffer.GetDimensions(width,height);
    float2 size = float2(width,height);
    int2 pixel = int2(position.xy);
    float4 world = Unproject(pixel,size);
    float depth = min(kVolumeRange,rcp(world.w));
    float2 coord = pixel*0.5;
    int2 lastTap = int2((uint2(width,height)-1u) >> 1);
    float2 f = frac(coord);
    float4 sum = 0;
    float weights = 0;
    [unroll]
    for (int i = 0; i < 4; ++i) {
        int2 offset = int2(i%2,i/2);
        int2 tap = min(int2(coord)+offset,lastTap);
        float d = min(kVolumeRange,rcp(Unproject(tap*2,size).w));
        float2 spatial = lerp(1-f,f,float2(offset));
        float difference = (d-depth)/max(0.25,0.06*depth);
        float weight = spatial.x*spatial.y*exp2(-difference*difference);
        sum += volume.Load(int3(tap,0))*weight;
        weights += weight;
    }
    float4 fog = sum/max(weights,1e-5);
    // Тонкий объект может не попасть ни в одну пробу. Оцениваем его
    // собственный путь в дымке, чтобы не перенести фон на контур.
    [branch]
    if (weights < 1e-4) {
        float3 delta = world.xyz/world.w-cameraPosition;
        float3 ray = normalize(delta);
        float path = min(length(delta),kVolumeRange);
        float density = RelativeDensity(cameraPosition.y+0.5*path*ray.y);
        float t = exp2(-path*density*fogDensity);
        fog = float4(FogBackground(ray)*(1-t),t);
    }
    Output result;
    result.hdr = fog;
    result.ambient = float4(0,0,0,fog.a);
    return result;
}
