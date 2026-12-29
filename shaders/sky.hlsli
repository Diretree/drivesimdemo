Texture2D<float4> skyView : register(t24);
TextureCube<float4> diffuseSky : register(t25);
TextureCube<float4> glossySky : register(t26);
SamplerState skySampler : register(s5);

float3 SkyRadiance(float3 direction, float daylightAmount, float3 sunDirection)
{
    float cosine = dot(direction.xz, sunDirection.xz) *
        rsqrt(max(1e-10, dot(direction.xz,direction.xz)*dot(sunDirection.xz,sunDirection.xz)));
    float2 uv = float2(acos(clamp(cosine,-1,1))/3.14159265, sqrt(saturate(direction.y)));
    float3 night = lerp(float3(0.025,0.035,0.065), float3(0.004,0.009,0.025), saturate(direction.y));
    return skyView.SampleLevel(skySampler, uv, 0).rgb + night * (1-daylightAmount);
}

float3 OvercastSky(float light)
{
    return lerp(float3(0.021,0.027,0.045), float3(0.34,0.40,0.47), light);
}

float3 DiffuseSky(float3 normal)
{
    return diffuseSky.SampleLevel(skySampler, normal, 0).rgb * ambientScale;
}

float3 GlossySky(float3 ray, float roughness)
{
    return glossySky.SampleLevel(skySampler, ray, saturate(roughness)*6).rgb;
}
