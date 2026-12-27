// Упрощённое безоблачное небо в линейном пространстве, без диска солнца.
// Используется и для фона, и для приближённого освещения сцены.
float3 SkyRadiance(float3 direction, float daylightAmount, float3 sunDirection)
{
    const float height = saturate(direction.y);
    const float3 horizon = float3(0.80f, 0.97f, 1.16f);
    const float3 zenith = float3(0.055f, 0.205f, 0.54f);

    // Угловые зависимости рассеяния: молекулы рассеивают по Рэлею,
    // а аэрозоли дают яркую дымку в направлении солнца (приближение Ми).
    const float mu = clamp(dot(direction, sunDirection), -1.0f, 1.0f);
    const float rayleighPhase = 0.75f * (1.0f + mu * mu);
    const float g = 0.76f; // насколько сильно аэрозоли рассеивают свет вперёд
    const float miePhase = (1.0f - g * g) / pow(1.0f + g * g - 2.0f * g * mu, 1.5f);
    // Цвета и силы подобраны художественно: это не интеграл по атмосфере.
    // У горизонта луч проходит более толстый слой аэрозолей.
    const float air = exp2(-4.2f * height);
    const float3 rayleigh = lerp(zenith, horizon, air) *
                            (0.65f + 0.35f * rayleighPhase);
    const float3 mie = float3(1.0f, 0.85f, 0.68f) * ((0.023f + 0.038f * air) * miePhase);
    const float3 daySky = rayleigh + mie;
    const float3 nightSky = lerp(float3(0.025f, 0.035f, 0.065f),
                                 float3(0.004f, 0.009f, 0.025f), height);
    // У горизонта небо теплеет, пока солнце находится рядом с горизонтом.
    const float sunset = 1.0f - smoothstep(0.0f, 0.35f, abs(sunDirection.y));
    const float horizonBand = pow(1.0f - height, 3.0f);
    // У горизонта тёплый свет проходит более длинный путь через атмосферу.
    const float3 dusk = lerp(float3(0.10f, 0.09f, 0.24f), float3(1.22f, 0.43f, 0.15f),
                            horizonBand);
    return lerp(nightSky, lerp(daySky, dusk + mie, sunset), daylightAmount);
}

float3 OvercastSky(float light)
{
    return lerp(float3(0.021f, 0.027f, 0.045f), float3(0.34f, 0.40f, 0.47f), light);
}
