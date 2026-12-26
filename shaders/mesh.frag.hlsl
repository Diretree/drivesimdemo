// Геометрический проход: сохраняем материал и нормаль без вычисления света.
#include "mesh.hlsli"

Texture2D albedoTexture : register(t0);
SamplerState albedoSampler : register(s0);

struct FragmentOutput
{
    float4 albedo : SV_Target0;
    float4 normal : SV_Target1;
    float4 material : SV_Target2;
};

// Сглаживание границ на ширину пикселя: разметка и рамы не должны
// превращаться в мигающий узор вдали. d — знаковое расстояние до края.
float Coverage(float d, float pixelWidth)
{
    return saturate(0.5f - d / max(pixelWidth, 0.0001f));
}

float Hash(float2 cell)
{
    float3 p = frac(cell.xyx * float3(0.1031f, 0.1030f, 0.0973f));
    p += dot(p, p.yzx + 33.33f);
    return frac((p.x + p.y) * p.z);
}

float Noise(float2 p)
{
    float2 cell = floor(p);
    float2 t = smoothstep(0, 1, frac(p));
    return lerp(lerp(Hash(cell), Hash(cell + float2(1, 0)), t.x),
                lerp(Hash(cell + float2(0, 1)), Hash(cell + 1), t.x), t.y);
}

FragmentOutput main(VertexOutput input)
{
    FragmentOutput output;
    const float3 normal = normalize(input.normal);
    output.normal = float4(normal, 1.0f);
    output.material = input.material;
    float3 color = input.color.rgb;
    float emission = 0;
    const uint kind = (uint)input.surface.x; // dsim::Surface
    const float2 xz = input.worldPosition.xz;
    const float2 metres = input.uv * 8; // масштаб из MeshFactory
    const float2 footprint = fwidth(metres);
    const float pixel = max(footprint.x, footprint.y);
    const float grain = (Noise(xz * 4) - 0.5f) * saturate(1 - length(fwidth(xz)) * 3);
    if (kind == 0) {
        color *= albedoTexture.Sample(albedoSampler, input.uv).rgb;
    } else if (kind == 2) {
        // Газон: крупные пятна травы и мелкая фактура у камеры.
        color *= 0.73f + 0.38f * Noise(xz / 13) + 0.16f * Noise(xz) + 0.22f * grain;
    } else if (kind == 3 || kind == 4) {
        const float2 tile = abs(frac(xz / 0.6f) - 0.5f);
        const float seam = smoothstep(0.465f, 0.5f, max(tile.x, tile.y));
        float3 paving = float3(0.48f, 0.45f, 0.395f) *
            (1 - 0.24f * seam * saturate(1 - length(fwidth(xz)) * 6) + 0.12f * grain);
        if (kind == 3) {
            color = paving;
        } else {
            // Бульвар: две полосы по 3,5 м, краевые линии и бордюр.
            const float across = abs(input.uv.y - 0.5f) * 14;
            const float aa = footprint.y * 1.75f;
            const float dash = Coverage(abs(frac(metres.x / 9) - 0.5f) * 9 - 1.5f, footprint.x);
            float paint = max(Coverage(across - 0.075f, aa) * dash,
                              Coverage(abs(across - 3.5f) - 0.07f, aa));
            color *= 0.91f + 0.18f * Noise(xz * 0.42f) + 0.32f * grain;
            color = lerp(color, float3(0.88f, 0.86f, 0.77f), paint * saturate(1 - aa));
            color = lerp(color, 0.65f.xxx, Coverage(3.9f - across, aa));
            color = lerp(color, paving, Coverage(4.1f - across, aa));
        }
    } else if (kind == 5 || kind == 6) {
        if (normal.y > 0.5f) {
            color = float3(0.235f, 0.25f, 0.26f) * (0.9f + 0.2f * Noise(xz * 0.3f));
        } else {
            // Модули 3,2 × 3 м. Витрины магазинов шире жилых окон.
            const bool shop = kind == 6;
            float2 cell = metres / float2(3.2f, 3.0f);
            float2 d = abs(frac(cell) - 0.5f) * float2(3.2f, 3.0f);
            float2 edge = d - (shop ? float2(1.38f, 1.08f) : float2(0.90f, 0.78f));
            float frame = max(edge.x, edge.y);
            float pane = Coverage(max(frame, 0.035f - d.x), pixel);
            float detail = 1 - smoothstep(0.65f, 2.8f, pixel);
            float seed = Hash(floor(cell) + floor(input.color.rg * 100));
            float3 glass = lerp(float3(0.036f, 0.067f, 0.088f), float3(0.20f, 0.32f, 0.41f), seed);
            float3 wall = color * (1 - 0.18f * Coverage(min(1.59f - d.x, 1.48f - d.y), pixel));
            if (shop && d.y > 1.18f) wall = float3(0.68f, 0.18f, 0.055f);
            wall = lerp(wall, 0.87f.xxx, Coverage(frame - 0.095f, pixel));
            float lit = step(0.71f, seed) * (1 - smoothstep(0.0f, 0.65f, daylight));
            glass = lerp(glass, float3(1, 0.57f, 0.22f), lit);
            emission = pane * lit * detail * 1.8f;
            color = lerp(color * (shop ? 0.55f : 0.77f), lerp(wall, glass, pane), detail);
            color *= lerp(0.48f, 1, smoothstep(0.58f, 0.65f, input.worldPosition.y));
            output.material.y = lerp(input.material.y, 0.28f, pane * detail);
        }
    } else if (kind == 7) {
        emission = 7 * (1 - smoothstep(0, 0.8f, daylight));
    } else if (kind == 8) {
        // Неоднородная листва: крупные пятна и мелкая фактура вблизи.
        float2 p = xz + input.worldPosition.y * float2(0.76f, -0.57f);
        color *= 0.64f + 0.72f * Noise(p * 1.8f) +
            (Noise(p * 9) - 0.5f) * saturate(1 - length(fwidth(p)) * 6);
    } else if (kind == 9) {
        // Габаритные огни светятся в темноте, тормоз усиливает их и днём.
        emission = 0.15f + 0.85f * (1 - daylight) + 4 * input.surface.z;
    }
    // Непрозрачная геометрия: свободный канал A хранит силу самосвечения.
    output.albedo = float4(color, emission);
    return output;
}
