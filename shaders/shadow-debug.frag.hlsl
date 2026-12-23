Texture2D<float> shadowMap : register(t1);

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    uint width, height;
    shadowMap.GetDimensions(width, height);
    const uint2 pixel = min(uint2(uv * float2(width, height)), uint2(width - 1, height - 1));
    const float depth = shadowMap.Load(int3(pixel, 0));
    return float4(depth.xxx, 1.0f);
}
