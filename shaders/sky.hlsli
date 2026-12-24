// Приближённый цвет неба в линейном пространстве, без диска солнца.
// Используется и для фона, и для рассеянного освещения сцены.
float3 SkyRadiance(float elevation, float daylightAmount, float sunHeight)
{
    const float height = saturate(elevation);
    const float3 horizon = float3(0.52f, 0.65f, 0.80f);
    const float3 zenith = float3(0.07f, 0.22f, 0.52f);
    const float3 daySky = lerp(horizon, zenith, pow(height, 0.45f));
    const float3 nightSky = lerp(float3(0.025f, 0.035f, 0.065f),
                                 float3(0.004f, 0.009f, 0.025f), height);
    // У горизонта небо теплеет, пока солнце находится рядом с горизонтом.
    const float sunset = 1.0f - smoothstep(0.0f, 0.35f, abs(sunHeight));
    const float horizonBand = pow(1.0f - height, 4.0f);
    return lerp(nightSky, daySky, daylightAmount) +
        float3(0.30f, 0.09f, 0.015f) * sunset * daylightAmount * horizonBand;
}
