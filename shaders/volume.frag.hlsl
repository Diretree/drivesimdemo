#include "mesh.hlsli"
#include "sky.hlsli"
#include "volume.hlsli"

Texture2DArray<float> shadowMap : register(t1);
SamplerComparisonState shadowSampler : register(s1);
Texture2D<float> depthBuffer : register(t5);

float SampleVolumeShadow(float3 p, uint layer)
{
    // Ортографическая проекция CSM, w=1. Одно аппаратное сравнение с
    // билинейной фильтрацией на шаг вместо полного PCF поверхности.
    float3 ndc = mul(float4(p,1), lightViewProj[layer]).xyz;
    float2 uv = ndc.xy * float2(0.5,-0.5) + 0.5;
    if (ndc.z <= 0 || ndc.z >= 1) return 1;
    return shadowMap.SampleCmpLevelZero(shadowSampler, float3(uv,layer), ndc.z);
}

float Visibility(float3 p, float viewDepth)
{
    if (viewDepth >= cascadeEnds.w) return 1;
    uint layer = viewDepth < cascadeEnds.x ? 0 : viewDepth < cascadeEnds.y ? 1 :
                 viewDepth < cascadeEnds.z ? 2 : 3;
    float visibility = SampleVolumeShadow(p,layer);
    // Используем те же границы перекрытия, что и у теней поверхностей.
    [branch]
    if (viewDepth > blendStarts[layer]) {
        float next = 1;
        if (layer+1 < kCascadeCount) next = SampleVolumeShadow(p,layer+1);
        float blend = smoothstep(blendStarts[layer],cascadeEnds[layer],viewDepth);
        return lerp(visibility,next,blend);
    }
    return visibility;
}

float4 main(float4 position : SV_Position) : SV_Target
{
    uint width, height;
    depthBuffer.GetDimensions(width,height);
    int2 pixel = int2(position.xy)*2;
    float z = depthBuffer.Load(int3(pixel,0));
    float2 ndc = (pixel+0.5)/float2(width,height)*float2(2,-2) + float2(-1,1);
    float4 world = mul(float4(ndc,z,1),invViewProj);
    float3 delta = world.xyz/world.w - cameraPosition;
    float distance = max(length(delta), 1e-5);
    float3 ray = delta/distance;
    float lengthLimit = z >= 1 ? kVolumeRange : min(distance,kVolumeRange);
    float viewScale = rcp(world.w*distance);
    float3 background = FogBackground(ray);
    float g = mieG;
    float mu = clamp(dot(ray,toSun),-1,1);
    float phase = (1-g*g)/(12.56637*pow(max(1+g*g-2*g*mu,1e-5),1.5));
    float3 sunlight = lunar > 0.5 ? 0 : lightColor * lightIntensity * phase * shaftStrength;
    bool traceShadows = lunar < 0.5 && shadowTexel > 0 && shadowStrength > 0;
    const int steps = 32;
    float ds = lengthLimit/steps;
    // Фиксированный Interleaved Gradient Noise: нет мерцания на стоянке без TAA.
    float jitter = frac(52.9829189*frac(dot(position.xy,float2(0.06711056,0.00583715))));
    float transmission = 1, lit = 0;
    [loop]
    for (int i = 0; i < steps; ++i) {
        float t = (i+jitter)*ds;
        float3 p = cameraPosition + ray*t;
        float segment = exp2(-ds*fogDensity*RelativeDensity(p.y));
        float visibility = 1;
        [branch]
        if (traceShadows)
            visibility = lerp(1,Visibility(p,t*viewScale),shadowStrength);
        lit += visibility * transmission * (1-segment);
        transmission *= segment;
    }
    return float4(background*(1-transmission) + sunlight*lit, transmission);
}
