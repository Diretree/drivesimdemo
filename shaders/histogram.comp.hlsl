#include "exposure.hlsli"

Texture2D<float4> scene : register(t0);
RWBuffer<uint> histogram : register(u0);
groupshared uint counts[kBins];

[numthreads(16,16,1)]
void main(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex)
{
    counts[index] = 0;
    GroupMemoryBarrierWithGroupSync();
    uint width, height;
    scene.GetDimensions(width,height);
    if (id.x < width && id.y < height) {
        float y = dot(scene.Load(int3(id.xy,0)).rgb,float3(0.2126,0.7152,0.0722));
        float normalized = saturate((log2(max(y,exp2(kMinLog)))-kMinLog)/kLogRange);
        uint bin = min(uint(normalized*kBins),kBins-1);
        InterlockedAdd(counts[bin],1);
    }
    // Потоки за краем кадра тоже должны пройти оба барьера.
    GroupMemoryBarrierWithGroupSync();
    if (counts[index]) InterlockedAdd(histogram[index],counts[index]);
}
