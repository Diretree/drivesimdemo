// Общие материалы основного прохода и кубической карты окружения.
#include "mesh.hlsli"

Texture2D albedoTexture : register(t0);
SamplerState albedoSampler : register(s0);
Texture2D cityDetail : register(t10);
SamplerState detailSampler : register(s3);
Texture2D groundMaps[12] : register(t12);
Texture2DArray wallColor : register(t33);
Texture2DArray wallNormal : register(t34);
Texture2DArray wallArm : register(t35);
SamplerState wallSampler : register(s6);

struct Ground
{
    float3 color;
    float2 slope;
    float roughness;
};

// Индекс — константа в месте вызова (SM5). UV растут вдоль +X и +Z;
// в карте DirectX зелёный канал направлен вдоль V.
float Noise(float2 p);

Ground SampleGround(uint first, float2 xz, float scale)
{
    Ground g;
    // Вторая проекция повёрнута на 37°. Микрорельеф сохраняет физический масштаб.
    float macro = Noise(xz / 21) - 0.5f;
    float2 uv = xz / scale;
    float2 largeUV = mul(float2x2(0.79864f, -0.60182f, 0.60182f, 0.79864f), xz)
                   / 15 + float2(0.37f, 0.71f);
    float2 arm = groundMaps[first + 2].Sample(detailSampler, uv).rg;
    float3 fine = groundMaps[first].Sample(detailSampler, uv).rgb;
    float3 coarse = groundMaps[first].Sample(detailSampler, largeUV).rgb;
    g.color = lerp(fine, coarse, 0.32f + 0.24f * macro) * lerp(0.65f, 1, arm.r)
            * (1 + macro * float3(0.27f, 0.21f, 0.15f));
    g.slope = groundMaps[first + 1].Sample(detailSampler, uv).rg * 2 - 1;
    g.roughness = clamp(arm.g + 0.14f * macro, 0.42f, 1);
    return g;
}

struct SurfaceData
{
    float4 albedo : SV_Target0;
    float4 normal : SV_Target1;
    float4 material : SV_Target2;
    float reactive : SV_Target3;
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

float Stroke(float2 p, float2 a, float2 b, float radius, float aa)
{
    float2 segment = b - a;
    float t = saturate(dot(p - a, segment) / dot(segment, segment));
    return Coverage(length(p - a - segment * t) - radius, aa);
}

// Пиктограмма на двустороннем щите. Начало координат в центре, Y вверх.
float3 CrossingSign(float2 p)
{
    float aa = max(fwidth(p.x), fwidth(p.y));
    float square = max(abs(p.x), abs(p.y));
    float3 color = lerp(float3(0.82f, 1, 0.018f), 0.93f.xxx, Coverage(square - 0.37f, aa));
    color = lerp(color, float3(0.012f, 0.085f, 0.52f), Coverage(square - 0.35f, aa));
    float triangleEdge = max(-0.26f - p.y, (abs(p.x) * 1.73f + p.y - 0.30f) * 0.5f);
    float triangleMask = Coverage(triangleEdge, aa);
    color = lerp(color, 0.95f.xxx, triangleMask);
    float2 hip = float2(0.025f, -0.07f), neck = float2(-0.025f, 0.053f);
    float ink = Coverage(length(p - float2(-0.04f, 0.125f)) - 0.038f, aa);
    ink = max(ink, Stroke(p, hip, neck, 0.032f, aa));
    ink = max(ink, Stroke(p, neck, float2(-0.106f, -0.047f), 0.017f, aa));
    ink = max(ink, Stroke(p, neck, float2(0.083f, -0.012f), 0.017f, aa));
    ink = max(ink, Stroke(p, hip, float2(-0.081f, -0.185f), 0.022f, aa));
    ink = max(ink, Stroke(p, hip, float2(0.139f, -0.185f), 0.022f, aa));
    float stripe = abs(frac(p.x * 10 + 0.5f) - 0.5f) * 0.1f;
    ink = max(ink, Coverage(max(stripe - 0.029f, abs(p.y + 0.235f) - 0.02f), aa));
    return lerp(color, 0.012f.xxx, ink * triangleMask);
}

// Восстанавливаем направление UV на стене, включая зеркальные грани куба.
float2 WindowSlope(float3 position, float3 normal, float2 uv)
{
    float3 dx = ddx(position), dy = ddy(position);
    float2 a = ddx(uv), b = ddy(uv);
    float orientation = sign(a.x*b.y - b.x*a.y);
    float3 u = dx*b.y - dy*a.y, v = dy*a.x - dx*b.x;
    float3 ray = position - cameraPosition;
    return orientation * float2(dot(ray,u), dot(ray,v))
         * rsqrt(max(float2(dot(u,u),dot(v,v)), 1e-20f)) / max(abs(dot(ray,normal)), 0.01f);
}

float3 Room(float2 p, float2 slope, float seed, float aa)
{
    // Метры от центра окна. Минимальный положительный параметр луча
    // выбирает одну из пяти плоскостей; передняя сторона открыта.
    float depth = 2.5f + 1.5f * seed;
    float2 halfSize = float2(1.7f, 1.55f);
    float2 travel = (halfSize - sign(slope)*p) / max(abs(slope), 0.0001f);
    float t = min(depth, min(travel.x, travel.y));
    float2 hit = p + slope*t;
    float3 paint = lerp(float3(.29,.32,.31),float3(.50,.40,.28),seed);
    float3 room = paint * (0.76f + 0.2f*hit.y);
    if (t == travel.y) {
        float2 tile = abs(frac(float2(hit.x,t)*1.5f)-.5f);
        float panel = 1-smoothstep(.15f,.23f,max(tile.x,tile.y));
        room = hit.y > 0 ? .42f + .56f*panel : .14f + .035f*panel;
    } else {
        float x = t == travel.x ? t-depth*.5f : hit.x;
        float2 rack = float2(x + (seed-.5f)*1.4f, hit.y+.48f);
        float height = seed < .33f ? .38f : .91f;
        float shelf = Coverage(max(abs(rack.x)-1.04f,abs(rack.y)-height),aa);
        float row = (rack.y+height)*3;
        float item = Hash(floor(float2(rack.x*6,row)) + seed);
        float3 goods = lerp(float3(.07,.12,.15),float3(.43,.20,.08),item);
        goods *= .55f + .45f*smoothstep(.06f,.18f,frac(row));
        room = lerp(room,goods,shelf);
        if (t == travel.x) room *= .63f;
    }
    // Прилавок ближе к стеклу смещается быстрее задних полок.
    float2 counter = p + slope*(.85f+.65f*seed);
    if (t > .85f+.65f*seed && seed > .33f)
        room = lerp(room,float3(.17,.13,.09),Coverage(max(abs(counter.x-.45f)-.85f,counter.y+.65f),aa));
    return room * (.68f + .32f*saturate(hit.y+.75f));
}

float3 WindowColor(float2 uv, float2 slope, float seed, float aa, bool shop,
                   float3 tint, out float emission)
{
    float close = 1-smoothstep(.035f,.15f,aa);
    float3 glass = tint;
    float shade = 1;
    [branch]
    if (shop && close > 0)
        glass = lerp(tint,Room((uv-.5f)*float2(2.76f,2.16f),slope,seed,aa),close*.78f);
    if (!shop) {
        float closed = frac(seed*7.31f);
        float blind = smoothstep(1-closed-.035f,1-closed+.035f,uv.y);
        float curtain = smoothstep(.40f-.32f*closed,.46f-.32f*closed,abs(uv.x-.5f));
        float cloth = seed < .5f ? blind : curtain;
        float fold = cos((seed < .5f ? uv.y*19 : uv.x*11)*6.283185f);
        shade = 1-cloth*(.42f+.13f*fold*close);
        glass = lerp(tint,float3(.36,.33,.28)*(.85f+.15f*fold*close),cloth*.70f);
    }
    float power = shop ? (.38f+.52f*seed)*lerp(.12f,1,step(.18f,seed)) : step(.69f,frac(seed*3.71f));
    float lit = power * (1-smoothstep(.02f,.65f,daylight));
    float gradient = .52f+.48f*smoothstep(0,1,uv.y);
    emission = lit*shade*gradient*(shop ? 1.18f : 1.85f);
    return lerp(glass,(.09f+glass*1.42f)*float3(1,.58f,.26f),saturate(lit*1.65f));
}

SurfaceData ReadSurface(VertexOutput input)
{
    SurfaceData output;
    const float3 normal = normalize(input.normal);
    output.normal = float4(normal, 1.0f);
    output.material = input.material;
    float3 color = input.color.rgb;
    float emission = 0;
    const uint kind = (uint)input.surface.x; // dsim::Surface
    // Машина, новые следы шин и геометрия, которую деформирует ветер.
    output.reactive = (input.surface.y < 0 || kind == 11 || (kind >= 22 && kind <= 25)) ? 1 : 0;
    const float2 xz = input.worldPosition.xz;
    const float2 metres = input.uv * 8; // масштаб из MeshFactory
    const float2 footprint = fwidth(metres);
    const float pixel = max(footprint.x, footprint.y);
    // Середины дуг у банка и магазина, метры вдоль скруглённой оси.
    const float centralDistance = min(metres.x - 426.1f, 772.5f - metres.x);
    const bool passage = kind == 4 && input.uv.y >= 4;
    const bool parking = kind == 4 && input.uv.y >= 2 && !passage;
    const bool driveway = kind == 26 && input.color.x == 0;
    const float halfRoad = driveway ? input.color.z * 0.5f : 3.9f;
    const float roadU = (input.uv.y - 0.5f) * (driveway ? input.color.z : 14);
    const float roadV = metres.x;
    const bool verge = kind == 4 && input.uv.y < 2 && roadU > 4.1f && centralDistance > 10;
    // У лент дорожек в цвете записаны общая ширина и ширина земляной кромки.
    float pathEdge = min(input.uv.y, 1 - input.uv.y) * input.color.x;
    bool pathFringe = kind == 3 && input.color.w == 1 && input.color.x > 3 && pathEdge < input.color.y;
    const bool schoolPath = (kind == 3 && input.color.w < 0) ||
        (verge && abs(dot(xz, input.color.xy) - input.color.z) < input.color.w);
    if (kind == 0) {
        color *= albedoTexture.Sample(albedoSampler, input.uv).rgb;
    } else if (kind == 26 && !driveway) {
        // Профиль улицы: число полос (0 у проезда), односторонность, ширина.
        const Ground asphalt = SampleGround(0, xz, 2.1f);
        float grain = cityDetail.Sample(detailSampler, xz / 8).g - 0.5f;
        float variation = Noise(xz * 0.42f);
        color = asphalt.color * (2.1f + 0.73f * variation + grain);
        float paint = 0;
        if (input.color.x > 0) {
            float lane = input.uv.y * input.color.x;
            float edge = min(input.uv.y, 1 - input.uv.y) * input.color.z;
            float aa = fwidth(edge);
            float divider = abs(frac(lane + 0.5f) - 0.5f) * input.color.z / input.color.x;
            float dash = 1 - step(3, metres.x % 12);
            if (input.color.y < 0.5f && abs(input.uv.y - 0.5f) * input.color.z < 0.38f) {
                divider = abs((0.5f - input.uv.y) * input.color.z);
                if (input.color.x >= 4) divider = abs(divider - 0.12f);
                dash = 1;
            }
            paint = max(Coverage(abs(edge - 0.18f) - 0.065f, aa),
                        Coverage(divider - 0.065f, aa) * dash * step(0.5f, edge));
            paint *= (1 - smoothstep(0.15f, 0.65f, aa)) * saturate(0.86f + grain);
        }
        color = lerp(color, float3(0.82f, 0.81f, 0.72f), paint);
        color *= lerp(1, 0.61f + paint * 0.28f, wetRoad);
        output.normal.xyz = normalize(normal + float3(asphalt.slope.x, 0, asphalt.slope.y) * 0.55f);
        output.material.y = lerp(asphalt.roughness, 0.34f, wetRoad);
        output.normal.a += wetRoad * smoothstep(0.60f, 0.82f, variation + grain * 0.3f)
                         * (1 - smoothstep(18, 45, rcp(input.position.w)));
    } else if (kind == 27) {
        float r = length(input.uv - 0.5f);
        float lens = Coverage(r - 0.455f, fwidth(r));
        color = lerp(0.015f.xxx, color * (0.06f + 0.94f * input.surface.z), lens);
        emission = 5 * input.surface.z * lens;
    } else if (kind == 28) {
        float stripe = frac((xz.x + xz.y + input.worldPosition.y * 0.6f) / 1.1f);
        color = lerp(color, float3(0.8f, 0.018f, 0.006f), step(0.5f, stripe));
        emission = 0.32f;
    } else if (parking) {
        const Ground asphalt = SampleGround(0, xz, 2.1f);
        const float4 tex = cityDetail.Sample(detailSampler, xz / 8) - 0.5f;
        const float depth = (input.uv.y - 2) * 14 - 4.1f;
        // Ширина места 2,6 м. Краска немного стёрта у въезда.
        const float stripeDistance = abs(frac(metres.x / 2.6f + 0.5f) - 0.5f) * 2.6f;
        const float paint = Coverage(stripeDistance - 0.045f, footprint.x) * smoothstep(0.16f, 0.5f, depth)
                          * saturate(0.73f + tex.r + tex.g) * (1 - smoothstep(0.12f, 0.5f, footprint.x));
        color = asphalt.color * (2.65f + 0.48f * Noise(xz) + tex.g) * float3(1.11f, 1, 0.88f);
        color = lerp(color, float3(0.78f, 0.74f, 0.63f), paint);
        color *= lerp(1, 0.65f, wetRoad);
        output.material.y = lerp(asphalt.roughness, 0.4f, wetRoad);
        output.normal.xyz = normalize(normal + float3(asphalt.slope.x, 0, asphalt.slope.y) * 0.52f);
    } else if (schoolPath) {
        // Асфальт подхода к гимназии, включая участок до бордюра.
        const Ground path = SampleGround(0, xz, 2.1f);
        const float4 tex = cityDetail.Sample(detailSampler, xz / 8) - 0.5f;
        const float patch = smoothstep(0.52f, 0.67f, Noise(xz*0.52f) + 0.25f*tex.r);
        color = path.color * (1.76f + 0.92f*tex.g - 0.42f*patch) * lerp(1, 0.65f, wetRoad);
        output.normal.xyz = normalize(normal + float3(path.slope.x, 0, path.slope.y) * 0.54f);
        output.material.y = lerp(path.roughness, 0.36f, wetRoad);
    } else if (kind == 2 || verge || pathFringe) {
        const float4 tex = cityDetail.Sample(detailSampler, xz / 8) - 0.5f;
        const Ground grass = SampleGround(6, xz, 2);
        const Ground soil = SampleGround(9, xz, 1.7f);
        // Пятна высохшей земли от нескольких сантиметров до нескольких метров.
        float dry = smoothstep(0.61f, 0.82f, Noise(xz / 6) * 0.65f + Noise(xz) * 0.35f
                               + tex.g * 0.52f + tex.r * 0.32f);
        float fringe = (Noise(xz * 1.8f) - 0.5f) * 0.38f + tex.g * 0.32f + tex.r * 0.12f;
        if (kind == 2) {
            float2 ab = input.color.zw - input.color.xy;
            float2 ap = xz - input.color.xy;
            float trail = length(ap - ab * saturate(dot(ap, ab) / max(dot(ab, ab), 0.001f)));
            dry = max(dry, 1 - smoothstep(0.33f, 0.79f, trail + fringe));
        } else if (pathFringe) {
            dry = max(dry, smoothstep(0, input.color.y, pathEdge + fringe * 0.45f));
        } else {
            float border = min(centralDistance - 10, roadU - 4.1f);
            if (input.color.w > 0)
                border = min(border, abs(dot(xz, input.color.xy) - input.color.z) - input.color.w);
            dry = max(dry, 1 - smoothstep(0.04f, 0.44f, border + fringe));
        }
        float meadow = Noise(xz / 16);
        color = lerp(grass.color * float3(1.15f, 2.15f, 1.10f) * (0.85f + meadow * 0.4f), soil.color, dry);
        float2 slope = lerp(grass.slope, soil.slope, dry);
        output.normal.xyz = normalize(normal + float3(slope.x, 0, slope.y) * 0.72f);
        output.material.y = lerp(lerp(grass.roughness, soil.roughness, dry), 0.56f, wetRoad);
        color *= 1 - wetRoad * (0.12f + 0.19f * dry);
    } else if (kind == 3 || kind == 4 || driveway) {
        const float4 tex = cityDetail.Sample(detailSampler, xz / 8) - 0.5f;
        const float2 surface = (kind == 4 && !passage) || driveway ? float2(roadV, roadU) : xz;
        const float2 span = fwidth(surface);
        const float2 tile = abs(frac(surface / 0.5f) - 0.5f) * 0.5f;
        const float2 joint = saturate(0.5f + (tile - 0.243f) / max(span, 0.001f));
        float variation = Hash(floor(surface * 2)) - 0.5f;
        const Ground concrete = SampleGround(3, xz, 1.65f);
        float3 paving = concrete.color * 0.74f *
            (1 + (0.12f * variation - 0.27f * max(joint.x, joint.y)) * saturate(1 - length(span) * 3)
             + 0.21f * tex.g);
        output.normal.xyz = normalize(normal + float3(concrete.slope.x, 0, concrete.slope.y) * 0.48f);
        output.material.y = concrete.roughness;
        if (kind == 3 || passage) {
            color = paving * lerp(1, 0.75f, wetRoad);
            if (kind == 3 && input.color.w == 0) color *= input.color.rgb;
            output.material.y = lerp(concrete.roughness, 0.48f, wetRoad);
        } else {
            const Ground asphalt = SampleGround(0, xz, 2.1f);
            float central = smoothstep(-8, -4, centralDistance);
            const float across = abs(surface.y);
            const float aa = span.y;
            const float edge = normal.y < 0.95f ? 1 : Coverage(halfRoad - across, aa);
            const float dash = Coverage(abs(frac(metres.x / 9) - 0.5f) * 9 - 1.5f, footprint.x);
            float paint = max(Coverage(across - 0.075f, aa) * dash,
                              Coverage(abs(across - 3.5f) - 0.07f, aa));
            paint *= 1 - central;
            // Зебра шириной 4 м: рисуем прямо на асфальте, без наложения мешей.
            float crosswalk = Coverage(abs(metres.x - input.surface.z) - 2, footprint.x);
            float bar = abs(frac(across / 0.9f + 0.5f) - 0.5f) * 0.9f;
            paint = max(paint, crosswalk * Coverage(bar - 0.23f, aa) * Coverage(across - 3.48f, aa));
            if (driveway) paint = 0;
            // Неровный стык двух проходов асфальтоукладчика и поперечные трещины.
            float seamOffset = (Noise(float2(surface.x * 0.24f, 1)) - 0.5f) * 0.19f
                             + tex.g * 0.06f + tex.r * 0.025f;
            float seam = Coverage(abs(surface.y + seamOffset) - 0.017f, aa);
            float section = floor(surface.x / 13);
            float split = (section + 0.25f + 0.5f * Hash(float2(section, 2))) * 13;
            float crack = Coverage(abs(surface.x - split + tex.g * 0.22f + tex.r * 0.05f)
                                   - 0.009f, span.x) * smoothstep(0.28f, 0.58f, Noise(xz * 0.7f));
            float damage = max(seam, crack) * (1 - smoothstep(0.05f, 0.38f, span.x));
            const float tracks = 1 - smoothstep(0.06f, 0.46f, abs(abs(across - 1.75f) - 0.75f));
            float curbDistance = halfRoad - across;
            float dust = 1 - smoothstep(0.04f, 0.55f + 0.28f * tex.g, curbDistance + tex.r * 0.09f);
            float width = max(span.x, span.y);
            // Один кандидат на ремонт на 19 м. Расстояние до скруглённого прямоугольника.
            float block = floor(roadV / 19);
            float seed = Hash(float2(block, 17));
            float2 centre = float2((block + 0.27f + 0.46f * seed) * 19,
                                   (Hash(float2(block, 8)) - 0.5f) * 4.8f);
            float2 q = abs(surface - centre) - float2(0.65f + seed * 1.4f, 0.42f + seed * 0.35f);
            float dist = length(max(q, 0)) + min(max(q.x, q.y), 0) - 0.15f + tex.g * 0.055f;
            float repair = Coverage(dist, width) * step(0.46f, seed) * (1 - smoothstep(0.35f, 1, width));
            float tar = Coverage(abs(dist) - 0.021f, width) * step(0.46f, seed)
                      * (1 - smoothstep(0.04f, 0.22f, width));
            damage *= 1 - repair;
            float3 sand = groundMaps[9].Sample(detailSampler, xz / 1.7f).rgb;
            float3 fresh = groundMaps[0].Sample(detailSampler, xz / 0.81f).rgb;
            color = asphalt.color * (2.05f + 0.69f * Noise(xz * 0.42f) + 0.92f * tex.g);
            color = lerp(color, fresh * 1.55f, repair);
            color *= (1 - 0.11f * tracks) * (1 - 0.62f * damage) * (1 - 0.56f * tar);
            color = lerp(color, sand * float3(1.28f, 1.19f, 1.06f), dust * 0.85f);
            float rough = asphalt.roughness - 0.12f * tracks - 0.085f * repair - 0.08f * tar;
            output.material.y = lerp(lerp(rough, 0.92f, dust), concrete.roughness, edge);
            float2 slope = lerp(asphalt.slope * (0.65f - 0.23f * repair), concrete.slope * 0.48f, edge);
            output.normal.xyz = normalize(normal + float3(slope.x, 0, slope.y));
            const float wear = saturate(0.92f + 0.85f * tex.g + tex.r);
            color = lerp(color, float3(0.88f, 0.86f, 0.77f), paint * wear * saturate(1 - aa));
            // Отдельные метровые секции бордюра с тёмным швом у асфальта.
            const float gap = Coverage(abs(frac(metres.x) - 0.5f) - 0.012f, span.x);
            const float3 curb = concrete.color * (0.62f + 0.19f * tex.g - 0.35f * gap * saturate(1 - span.x * 2));
            color *= 1 - 0.42f * Coverage(abs(curbDistance - 0.01f) - 0.03f, aa);
            color = lerp(color, curb, edge);
            if (!driveway) color = lerp(color, paving, Coverage(4.1f - across, aa));
            if (wetRoad > 0 && curbDistance > 0.04f) {
                // Вода задерживается в колеях и у обочины. В луже рельеф
                // асфальта скрыт под тонкой плёнкой, остаётся слабая рябь.
                const float fill = 0.68f * Noise(xz * 0.81f) + 0.24f * Noise(xz * 2.4f)
                                 + 0.19f * tracks + 0.4f * damage + 0.14f * tex.g
                                 + 0.26f * (1 - smoothstep(0.06f, 0.27f, abs(curbDistance - 0.39f)));
                // Сначала остаются только глубокие участки луж, затем плёнка.
                const float puddle = smoothstep(0.58f, 0.81f, fill - (1 - wetRoad) * 0.68f)
                                   * wetRoad * (1 - dust) * (1 - 0.48f * repair);
                color *= lerp(1, lerp(0.58f, 0.89f, paint), wetRoad);
                float wetRough = 0.42f - 0.12f * tracks - 0.08f * repair - 0.06f * tar;
                output.material.y = lerp(output.material.y, lerp(wetRough, 0.74f, dust), wetRoad);
                output.material.y = lerp(output.material.y, 0.14f - 0.04f * tracks, puddle);
                float2 water = tex.ba * lerp(0.11f, 0.016f, puddle) * (1 - 0.55f * tracks);
                // Расходящиеся круги от капель. За 32 с фаза делает ровно 64 оборота.
                if (rain > 0 && puddle > 0) {
                    float2 cell = xz * 3;
                    float2 delta = frac(cell) - 0.5f;
                    float age = frac(rainTime * 2 + Hash(floor(cell)));
                    float wave = length(delta) - age * 0.45f;
                    float ripple = sin(wave * 58) * saturate(1 - abs(wave) * 10) * (1 - age);
                    water += delta * ripple * (0.36f * rain * puddle) * (1 - smoothstep(4, 14, rcp(input.position.w)));
                }
                float3 film = normal + float3(water.x, 0, water.y);
                output.normal.xyz = normalize(lerp(output.normal.xyz, film, wetRoad * (1 - dust)));
                // Альфа нормали: 0 — небо, 1 — поверхность, сверх 1 — доля отражения.
                const float fade = 1 - smoothstep(18, 45, rcp(input.position.w));
                output.normal.a += max(puddle, wetRoad * tracks * 0.24f) * fade;
            }
            // Люк исключается целиком, если его край может задеть зебру.
            float bay = floor(roadV / 63);
            float station = (bay + 0.2f + 0.6f * Hash(float2(bay, 31))) * 63;
            float side = Hash(float2(bay, 57)) < 0.5f ? -1 : 1;
            float2 lid = surface - float2(station, side * 2.06f);
            float radius = length(lid);
            float cover = Coverage(radius - 0.38f, width) * (1 - smoothstep(0.1f, 0.38f, width));
            // Аналитическая карта нормалей: насечка в мировых осях и кольцо крышки.
            float2 dx = ddx(xz), dy = ddy(xz);
            // Переводим направление от центра из дорожных координат в XZ даже на поворотах.
            float2 ds = ddx(surface), dt = ddy(surface);
            float2 radial = dx * (dt.y * lid.x - dt.x * lid.y) + dy * (ds.x * lid.y - ds.y * lid.x);
            [branch] if (!driveway && cover > 0 && abs(station - input.surface.z) > 2.42f) {
                radial *= sign(ds.x * dt.y - ds.y * dt.x) * rsqrt(max(dot(radial, radial), 1e-18f));
                float groove = Coverage(abs(radius - 0.326f) - 0.009f, width);
                float2 ribs = sin(xz * 104.72f) * (1 - smoothstep(0.012f, 0.055f, width));
                float2 relief = ribs * 0.23f * Coverage(radius - 0.30f, width)
                              + radial * (0.44f * groove * sign(0.326f - radius));
                float3 iron = float3(0.115f, 0.103f, 0.09f) * (1 + tex.g * 0.38f - groove * 0.76f);
                color = lerp(color, iron * (1 - wetRoad * 0.24f), cover);
                output.material.xy = lerp(output.material.xy, float2(0.75f, 0.45f - 0.18f * wetRoad), cover);
                output.normal.xyz = normalize(lerp(output.normal.xyz, normal + float3(relief.x, 0, relief.y), cover));
                output.normal.a = lerp(output.normal.a, 1, cover);
            }
        }
    } else if (kind == 5 || kind == 6 || (kind >= 15 && kind <= 17) || kind == 29 || kind == 30) {
        if (kind == 29 && input.color.w == -2 && abs(normal.y) > 0.5f) {
            float3 uv = float3(xz / 2, 4);
            float2 arm = wallArm.Sample(wallSampler, uv).rg;
            color = wallColor.Sample(wallSampler, uv).rgb * arm.r;
            output.material.y = arm.g;
            float2 slope = wallNormal.Sample(wallSampler, uv).rg * 2 - 1;
            output.normal.xyz = normalize(normal + float3(slope.x, 0, slope.y));
        } else if (abs(normal.y) > 0.5f) {
            color = float3(0.235f, 0.25f, 0.26f) * (0.9f + 0.2f * Noise(xz * 0.3f));
        } else {
            // Модули 3,2 × 3 м. Витрины магазинов шире жилых окон.
            const bool shop = kind == 6 || kind == 17 || kind == 30;
            float2 cell = metres / float2(3.2f, 3.0f);
            float2 local = (frac(cell) - 0.5f) * float2(3.2f, 3.0f);
            float2 d = abs(local);
            float2 edge = d - (shop ? float2(1.38f, 1.08f) : float2(0.90f, 0.78f));
            float frame = max(edge.x, edge.y);
            // Внутренние переплёты и верхняя фрамуга.
            float bars = max(Coverage(d.x - 0.035f, footprint.x),
                             Coverage(abs(local.y - (shop ? 0.56f : 0.39f)) - 0.027f, footprint.y));
            float pane = Coverage(frame, pixel) * (1 - bars * (1 - smoothstep(0.10f, 0.29f, pixel)));
            // У павильонов один этаж; под свесом крыши остаётся полоса кирпича.
            if (kind == 29 || (kind == 17 && input.worldPosition.y >= 3)) pane = 0;
            float detail = 1 - smoothstep(0.65f, 2.8f, pixel);
            float seed = Hash(floor(cell) + floor(input.color.rg * 100));
            float3 glass = lerp(float3(0.036f, 0.067f, 0.088f), float3(0.20f, 0.32f, 0.41f), seed);
            // Оболочки из Game.cpp кодируют высоту и младший байт ID в альфе.
            float code = round(abs(input.color.w));
            float roof = floor(code / 256) * 0.1f;
            float house = Hash(float2(code % 256, 17));
            float y = input.worldPosition.y;
            float wear = Noise((xz + y * float2(0.53f, -0.78f)) / 9 + house * 31);
            // Слои: панель, силикат, охра, штукатурка, бетон. Не вращаем ряды кладки.
            float bay = floor(cell.x) % 8;
            bool accent = (kind == 16 && (bay == 2 || bay == 3)) ||
                          (kind == 29 && input.color.w == 2);
            bool brick = kind == 15 || (kind == 29 && input.color.w > 0) || accent;
            bool base = y < 0.42f || (kind == 29 && input.color.w == -2);
            float layer = base ? 4 : accent ? 2 : brick ? 1 : (shop || kind == 29 || y < 3) ? 3 : 0;
            float2 uv = float2(metres.x, -y);
            float2 scale = brick && !base ? float2(2.08f, 2.4f) : float2(2, 2);
            float3 coords = float3(uv / scale + house, layer);
            float2 du = ddx(uv) / scale, dv = ddy(uv) / scale;
            float2 arm = wallArm.SampleGrad(wallSampler, coords, du, dv).rg;
            float3 wall = wallColor.SampleGrad(wallSampler, coords, du, dv).rgb * arm.r;
            // Красный кирпич Кулибина, 6А; ARM и нормали исходного PBR-слоя сохраняются.
            if (kind == 15 && input.color.r == 0.42f && input.color.g == 0.16f && !base)
                wall *= float3(1.05f, 0.31f, 0.17f);
            float2 slope = wallNormal.SampleGrad(wallSampler, coords, du, dv).rg * 2 - 1;
            if (layer == 0) {
                wall *= color / 0.62f * (1 + (seed - 0.5f) * 0.09f);
                wall *= 1 - 0.4f * Coverage(min(1.58f - d.x, 1.48f - d.y), pixel);
            }
            if (layer == 3) wall *= lerp(1, color / 0.62f, 0.36f);
            wall *= 1 + (house - 0.5f) * 0.09f + (wear - 0.5f) * 0.15f;

            // Расстояние вниз от ближайшего подоконника, в том числе через границу этажа.
            float below = frac((-local.y - (shop ? 1.08f : 0.78f)) / 3) * 3;
            float sill = (1 - smoothstep(0.03f, 0.34f, abs(edge.x)))
                       * (1 - smoothstep(0.12f, 1.28f, below));
            if (kind == 29 || (kind == 17 && y + below >= 3)) sill = 0;
            float parapet = roof > 0 ? 1 - smoothstep(0.1f, 1.65f, roof - y) : 0;
            float runoff = Noise(metres * float2(5, 0.38f) + house * 19);
            float streak = max(sill, parapet) * smoothstep(0.32f, 0.88f, runoff)
                         * (1 - smoothstep(0.06f, 0.28f, pixel));
            wall *= 1 - streak * (0.13f + 0.19f * wetRoad);
            float3 tangent = cross(float3(0, 1, 0), normal);
            float2 along = float2(dot(ddx(input.worldPosition), tangent), dot(ddy(input.worldPosition), tangent));
            tangent *= sign(dot(along, float2(du.x, dv.x)));
            output.normal.xyz = normalize(normal + (tangent * slope.x - float3(0, slope.y, 0)) * (1 - pane));
            // Стены арок, подстанций и гаражей глухие: пропускаем и рамы, и стекло.
            if (kind == 29) {
                color = wall;
                output.material.y = arm.g;
            } else {
                float2 windowUv = .5f + local / (shop ? float2(2.76f,2.16f) : float2(1.8f,1.56f));
                glass = WindowColor(windowUv,WindowSlope(input.worldPosition,normal,metres),
                                    seed,pixel,shop,glass,emission);
                glass *= 1 - 0.42f * Coverage(-frame - 0.11f, pixel);
                wall *= 1 - 0.36f * Coverage(frame - 0.16f, pixel);
                if (shop && kind != 30 && d.y > 1.18f) wall = kind == 17 ? float3(0.43f, 0.05f, 0.025f)
                                                           : float3(0.68f, 0.18f, 0.055f);
                if (kind != 17 || input.worldPosition.y < 3)
                    wall = lerp(wall, (shop ? 0.48f : 0.87f).xxx, Coverage(frame - 0.078f, pixel));
                emission *= pane * detail;
                if (pane*detail > .5f) output.normal.a = .52f;
                color = lerp(color * (shop ? 0.55f : 0.77f), lerp(wall, glass, pane), detail);
                output.material.y = lerp(arm.g, .06f+.05f*seed, pane * detail);
            }
            // Брызги у основания стены не затрагивают стекло.
            float splashHeight = lerp(0.6f, 1.1f, saturate(wear + runoff * 0.5f - 0.25f));
            float splash = (1 - pane) * (1 - smoothstep(0.12f, splashHeight, y));
            color *= 1 - splash * (0.32f + 0.10f * wetRoad);
            float rough = output.material.y - (1 - pane) * streak * (0.035f + 0.1f * wetRoad);
            output.material.y = lerp(saturate(rough), 0.90f + 0.05f * wear, splash);
        }
    } else if (kind == 31) {
        // Лента остекления. В альфе цвета — число секций, на одну ленту
        // приходится один экземпляр куба независимо от числа рам.
        float2 uv = input.uv;
        float count = abs(input.color.w);
        float u = uv.x * count;
        float2 aa = fwidth(float2(u, uv.y));
        // Уровень берём по центру ленты, иначе граница этажа режет стекло.
        float level = input.color.w < 0 ? floor((input.worldPosition.y-.6f)/3.45f) :
                      (input.worldPosition.y > 3.75f ? 1 : 0);
        float seed = Hash(float2(floor(u),level) + floor(color.rg*100));
        if (count <= 2) seed = .61f;
        float3 glass = WindowColor(float2(frac(u),uv.y),WindowSlope(input.worldPosition,normal,uv),
            seed,max(aa.x,aa.y)*2,input.color.w>0,color*(.55f+.4f*seed),emission);
        float frame = max(Coverage(abs(frac(u + 0.5f) - 0.5f) - 0.029f, aa.x),
                          Coverage(abs(uv.y - 0.76f) - 0.016f, aa.y));
        frame = max(frame, Coverage(min(uv.y, 1-uv.y) - 0.035f, aa.y));
        color = lerp(glass, float3(0.69f, 0.71f, 0.72f), frame);
        emission *= 1-frame;
        if (input.color.w > 0 && level > 0) emission *= .48f;
        if (frame < .5f) output.normal.a = .52f;
        output.material.y = lerp(.06f+.05f*seed, 0.63f, frame);
    } else if (kind == 21) {
        // Оттенки четырёх стёкол, отражение неба и горизонтальная фрамуга.
        float seed = Hash(float2(floor(input.uv.x * 4), floor(input.worldPosition.y / 3)));
        color *= (0.48f + 0.48f * seed) * (0.62f + 0.72f * input.uv.y);
        color += float3(0.055f, 0.08f, 0.12f) * daylight * smoothstep(0.52f, 1, input.uv.y);
        float frame = Coverage(abs(input.uv.y - 0.76f) - 0.014f, fwidth(input.uv.y));
        color = lerp(color, 0.56f.xxx, frame);
        output.material.y = lerp(0.23f, 0.65f, frame);
    } else if (kind == 20 && input.surface.y > 0) {
        // Круглая решётка на лицевой панели наружного блока кондиционера.
        float2 p = (input.uv - float2(0.61f, 0.5f)) * float2(0.83f, 0.54f);
        float r = length(p);
        float aa = max(fwidth(r), 0.0001f);
        float grille = lerp(0.16f, 0.31f + 0.16f * cos(320 * r), 1 - smoothstep(0.004f, 0.015f, aa));
        color = lerp(color, grille.xxx, Coverage(r - 0.226f, aa));
        color = lerp(color, 0.075f.xxx, Coverage(r - 0.061f, aa));
        output.material.y = 0.53f;
    } else if (kind == 19) {
        // Рёбра кровельного листа идут по скату. Вдали оставляем средний цвет.
        float u = input.uv.x / 0.18f;
        float fade = 1 - smoothstep(0.18f, 0.65f, fwidth(u));
        float rib = smoothstep(0.36f, 0.45f, abs(frac(u) - 0.5f));
        color *= 0.98f + 0.08f * Noise(xz * 0.8f) - 0.18f * rib * fade;
        float3 across = normalize(cross(float3(0, 1, 0), normal));
        output.normal.xyz = normalize(normal + across * (0.18f * sin(u * 6.283185f) * fade));
        output.material.y = 0.46f;
    } else if (kind == 18) {
        color = CrossingSign(input.uv - 0.5f);
        emission = 0.22f * (1 - daylight);
    } else if (kind == 7) {
        emission = 7 * lampPower;
    } else if (kind == 25) {
        color *= lerp(float3(0.37f, 0.46f, 0.31f), float3(1.34f, 1.12f, 0.88f), input.uv.y);
    } else if (kind == 22 || kind == 24) {
        color *= albedoTexture.Sample(albedoSampler, input.uv).rgb;
        if (kind == 22) {
            float wash = 1 - smoothstep(1.05f, 1.15f, input.worldPosition.y + 0.12f * Noise(xz * 16));
            color = lerp(color, float3(0.55f, 0.54f, 0.48f) + color, wash);
        }
    } else if (kind == 23) {
        float4 twig = albedoTexture.Sample(albedoSampler, input.uv);
        CutSprig(twig.a, input.surface.z);
        color *= twig.rgb * LeafBrightness(input.worldPosition.y);
        // Нулевой показатель блика отмечает тонкую листву в G-buffer.
        output.material.w = 0;
    } else if (kind == 8) {
        // Три проекции сохраняют масштаб листвы на боках и снизу кроны.
        float3 w = normal * normal;
        w *= w;
        w /= w.x + w.y + w.z;
        const float3 p = input.worldPosition / 8;
        const float4 tex = cityDetail.Sample(detailSampler, p.yz) * w.x
                         + cityDetail.Sample(detailSampler, p.xz) * w.y
                         + cityDetail.Sample(detailSampler, p.xy) * w.z - 0.5f;
        color *= 0.73f + 0.54f * Noise(xz * 1.8f) + 1.5f * tex.g + 0.75f * tex.r;
        output.normal.xyz = normalize(normal + float3(tex.b, tex.g, tex.a) * 0.85f);
    } else if (kind == 9) {
        // Габаритные огни светятся в темноте, тормоз усиливает их и днём.
        emission = 0.15f + 0.85f * (1 - daylight) + 4 * input.surface.z;
    } else if (kind == 10) {
        // Световая надпись остаётся читаемой на теневой стороне фасада.
        emission = lerp(1.7f, 0.48f, daylight);
    } else if (kind == 11) {
        // Продольные канавки протектора и зерно асфальта.
        const float groove = smoothstep(0.35f, 0.48f, abs(frac(input.uv.x * 4) - 0.5f));
        color *= 0.65f + 0.6f * cityDetail.Sample(detailSampler, xz / 8).g + 0.58f * groove;
    } else if (kind == 12) {
        // A=0 — небо, [0.55;0.95] — вес лака, 1 — обычная поверхность, >1 — лужа.
        output.normal.a = 0.55f + 0.4f * saturate(input.surface.w);
        // На дверях и капоте U хранит знаковое расстояние до шва,
        // V=1 отмечает наличие данных. Считаем долю пикселя внутри
        // зазора 4,5 мм, в том числе когда зазор уже одного пикселя.
        if (input.uv.y > 0.5f) {
            const float span = max(footprint.x / 8, 0.00001f);
            const float d = input.uv.x;
            const float gap = Coverage(d - 0.00225f, span) - Coverage(d + 0.00225f, span);
            color *= 1 - 0.97f * gap;
            output.normal.a = lerp(output.normal.a, 0.55f, gap);
        }
    } else if (kind == 13) {
        // Светлая эмаль и подсветка номерного знака в сумерках.
        color *= albedoTexture.Sample(albedoSampler, input.uv).rgb;
        emission = lerp(0.52f, 0.20f, daylight);
    } else if (kind == 14) {
        // Световоды ДХО видны и в полдень. Диоды ближнего света
        // включаются в сумерках вместе с уличными фонарями (группа 7).
        emission = lerp(0.83f, 5.5f, lampPower);
    }
    // Непрозрачная геометрия: свободный канал A хранит силу самосвечения.
    output.albedo = float4(color, emission);
    return output;
}
