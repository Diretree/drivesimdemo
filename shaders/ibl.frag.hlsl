#include "cube.hlsli"
TextureCube<float4> sourceSky : register(t29);
SamplerState skySampler : register(s5);

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    float3 n = CubeDirection(uv);
    if (!diffusePass && roughness == 0) return sourceSky.SampleLevel(skySampler,n,0);
    float3 t = normalize(cross(abs(n.y)<0.999 ? float3(0,1,0) : float3(1,0,0), n));
    float3 b = cross(n,t);
    float alpha = roughness*roughness;
    float4 sum = 0;
    uint count = diffusePass ? 128 : 64;
    [loop]
    for (uint i = 0; i < count; ++i) {
        float phi = 6.2831853 * i/count;
        float u = reversebits(i) * 2.3283064365386963e-10;
        // Косинусная выборка даёт E/π. Для GGX выбираем полувектор при V=N.
        float z = sqrt((1-u)/(diffusePass ? 1 : 1+(alpha*alpha-1)*u));
        float3 h = n*z + (cos(phi)*t + sin(phi)*b)*sqrt(saturate(1-z*z));
        float3 l = diffusePass ? h : reflect(-n,h);
        float w = diffusePass ? 1 : saturate(dot(n,l));
        sum += float4(sourceSky.SampleLevel(skySampler,l,0).rgb,1)*w;
    }
    return float4(sum.rgb / sum.w,1);
}
