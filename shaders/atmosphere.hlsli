// Сферическая атмосфера: расстояния в км, коэффициенты в км⁻¹.
static const float kEarth = 6360;
static const float kTop = 6460;
static const float kPi = 3.14159265;
Texture2D<float4> transmittance : register(t27);
Texture2D<float4> multiple : register(t28);
SamplerState lutSampler : register(s5);

float Horizon(float r)
{
    return -sqrt(saturate((r - kEarth) * (r + kEarth) / (r * r)));
}

float PathLength(float r, float mu)
{
    float b = r * mu;
    if (mu < Horizon(r))
        return -b - sqrt(max(0, b*b - (r-kEarth)*(r+kEarth)));
    return sqrt(max(0, b*b + (kTop-r)*(kTop+r))) - b;
}

float3 Medium(float h, out float3 rayleigh, out float mie)
{
    rayleigh = float3(0.005802, 0.013558, 0.0331) * exp(-h / 8);
    mie = 0.003996 * exp(-h / 1.2);
    float ozone = saturate(1 - abs(h - 25) / 15);
    return rayleigh + mie * 1.11 + ozone * float3(0.00065, 0.001881, 0.000085);
}

float3 SunTransmission(float r, float mu)
{
    float edge = Horizon(r);
    float2 uv = sqrt(saturate(float2((mu-edge)/(1-edge), (r-kEarth)/(kTop-kEarth))));
    return mu < edge ? 0 : transmittance.SampleLevel(lutSampler, uv, 0).rgb;
}

// Интеграл источника вдоль луча. Для средней по сфере энергии считаем
// также долю рассеяния единичного изотропного поля (ряд Хиллэра).
float3 Integrate(float r, float3 v, float3 sun, bool isotropic, out float3 feedback)
{
    float mu = clamp(dot(v, sun), -1, 1);
    float phaseR = 3 * (1 + mu*mu) / (16*kPi);
    const float g = 0.8;
    float phaseM = (1-g*g) / (4*kPi * pow(1+g*g-2*g*mu, 1.5));
    if (isotropic) phaseR = phaseM = 1 / (4*kPi);
    float distance = PathLength(r, v.y);
    int count = isotropic ? 20 : 32;
    float3 throughput = 1, sum = 0;
    feedback = 0;
    [loop]
    for (int i = 0; i < count; ++i) {
        float a = float(i)/count, b = float(i+1)/count;
        float ds = distance * (b*b-a*a);
        float3 p = float3(0,r,0) + v * (distance*a*a + 0.5*ds);
        float radius = length(p);
        float h = max(0, radius-kEarth);
        float cosine = dot(p,sun)/radius;
        float3 betaR;
        float betaM;
        float3 extinction = Medium(h, betaR, betaM);
        float3 segment = exp(-ds * extinction);
        float3 weight = throughput * (1-segment) / max(extinction, 1e-10);
        float3 source = SunTransmission(radius, cosine) * (phaseR*betaR + phaseM*betaM);
        if (!isotropic)
            source += (betaR+betaM) * multiple.SampleLevel(lutSampler,
                float2(0.5+0.5*cosine, sqrt(h/(kTop-kEarth))), 0).rgb;
        sum += weight * source;
        feedback += weight * (betaR+betaM);
        throughput *= segment;
    }
    if (v.y < Horizon(r)) {
        float cosine = dot(float3(0,r,0) + distance*v, sun)/kEarth;
        sum += throughput * (0.18/kPi) * saturate(cosine) * SunTransmission(kEarth, cosine);
    }
    return sum;
}
