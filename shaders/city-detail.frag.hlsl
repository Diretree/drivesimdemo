// При загрузке города один раз строим бесшовную карту микрорельефа.
// Координаты узлов заворачиваем до хеширования, включая соседей на шве.
float Hash(uint2 cell, uint period)
{
    cell &= period - 1; // все периоды — степени двойки
    uint h = cell.x * 1597334677u ^ cell.y * 3812015801u;
    h ^= h >> 16;
    h *= 2246822519u;
    h ^= h >> 13;
    return (h & 65535u) / 65535.0f;
}

float Layer(float2 uv, uint period)
{
    float2 p = uv * period;
    uint2 cell = (uint2)p;
    float2 t = smoothstep(0, 1, frac(p));
    return lerp(lerp(Hash(cell, period), Hash(cell + uint2(1, 0), period), t.x),
                lerp(Hash(cell + uint2(0, 1), period), Hash(cell + 1, period), t.x), t.y);
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    // R — зерно, G — пятна размером 3–25 см на участке 8 м.
    // BA — наклон микрорельефа. При усреднении в mip-уровнях он стремится к нулю.
    float grit = 0.30f * Hash((uint2)position.xy, 2048) + 0.44f * Layer(uv, 1024)
               + 0.26f * Layer(uv, 512);
    float patches = 0.40f * Layer(uv, 256) + 0.35f * Layer(uv, 128) + 0.25f * Layer(uv, 32);
    return float4(grit, patches, 0.5f + ddx(grit), 0.5f + ddy(grit));
}
