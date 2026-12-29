// У ближнего слоя и дальней дымки общая граница и профиль плотности.
static const float kVolumeRange = 180.0f;
static const float kHalfDensityHeight = 55.0f;

float RelativeDensity(float height)
{
    return exp2(-max(0, height) / kHalfDensityHeight);
}

float3 FogBackground(float3 ray)
{
    float3 air = lerp(SkyRadiance(ray, daylight, toSun), OvercastSky(daylight), rain);
    return lerp(air, fogColor, 0.18);
}
