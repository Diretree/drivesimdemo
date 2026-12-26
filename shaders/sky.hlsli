// Упрощённое безоблачное небо в линейном пространстве, без диска солнца.
// Используется и для фона, и для приближённого освещения сцены.
float3 SkyRadiance(float3 direction, float daylightAmount, float3 sunDirection)
{
    const float height = saturate(direction.y);
    const float3 horizon = float3(0.52f, 0.65f, 0.80f);
    const float3 zenith = float3(0.07f, 0.22f, 0.52f);

    // Угловые зависимости рассеяния: молекулы рассеивают по Рэлею,
    // а аэрозоли дают яркую дымку в направлении солнца (приближение Ми).
    const float mu = clamp(dot(direction, sunDirection), -1.0f, 1.0f);
    const float rayleighPhase = 0.75f * (1.0f + mu * mu);
    const float g = 0.76f; // насколько сильно аэрозоли рассеивают свет вперёд
    const float miePhase = (1.0f - g * g) / pow(1.0f + g * g - 2.0f * g * mu, 1.5f);
    // Цвета и силы подобраны художественно: это не интеграл по атмосфере.
    const float3 rayleigh = lerp(horizon, zenith, pow(height, 0.45f)) *
                            (0.65f + 0.35f * rayleighPhase);
    const float3 mie = float3(1.0f, 0.75f, 0.48f) * (0.015f * miePhase);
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
