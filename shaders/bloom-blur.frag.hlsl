// Небольшое гауссово размытие в половинном разрешении.
Texture2D<float4> brightScene : register(t3);

float4 main(float4 position : SV_Position) : SV_Target
{
    uint width, height;
    brightScene.GetDimensions(width, height);
    const int2 pixel = int2(position.xy);
    const int2 limit = int2(width - 1, height - 1);
    // Биномиальные веса в сумме дают 16 по каждой оси: 16 * 16 = 256.
    const float weights[5] = { 1.0f, 4.0f, 6.0f, 4.0f, 1.0f };
    float3 result = 0.0f;
    [unroll]
    for (int y = -2; y <= 2; ++y) {
        [unroll]
        for (int x = -2; x <= 2; ++x) {
            // Шаг в два текселя расширяет мягкое свечение при том же числе выборок.
            const int2 samplePosition = clamp(pixel + int2(x, y) * 2, int2(0, 0), limit);
            result += brightScene.Load(int3(samplePosition, 0)).rgb * weights[x + 2] * weights[y + 2];
        }
    }
    return float4(result / 256.0f, 1.0f);
}
