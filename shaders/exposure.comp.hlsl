#include "mesh.hlsli"
#include "exposure.hlsli"

RWBuffer<uint> histogram : register(u0);
RWBuffer<float> exposure : register(u1);

[numthreads(1,1,1)]
void main()
{
    float ev = manualEV;
    if (autoExposure > 0) {
        uint trim = pixelCount / 20;
        uint start = 0;
        float sum = 0;
        [loop]
        for (uint i = 0; i < kBins; ++i) {
            uint end = start + histogram[i];
            // Пересекаем диапазон корзины с центральными 90% выборки.
            uint left = max(start,trim);
            uint count = max(left,min(end,pixelCount-trim))-left;
            sum += count*(kMinLog+(i+0.5)*kLogRange/kBins);
            start = end;
        }
        float meanLog = sum / max(1u,pixelCount-2u*trim);
        float target = clamp(log2(0.18)-meanLog,minEV,maxEV);
        float previous = log2(max(exposure[0],1e-6));
        float rate = target < previous ? lightRate : darkRate;
        ev = resetExposure > 0 ? target : clamp(
            lerp(previous,target,1-exp(-rate*exposureDt)),minEV,maxEV);
    }
    exposure[0] = exp2(ev);
}
