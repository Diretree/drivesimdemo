struct FacadeProbe
{
    float4 wall;  // XZ, полудлина, высота источника
    float4 front; // нормаль XZ, вынос стекла, высота стены
};

struct LampAxis
{
    float3 direction;
    int shadowSlice;
};

cbuffer StreetLights : register(b1)
{
    float4 lamps[8];
    LampAxis lampAxes[8];
    FacadeProbe facades[4];
    float4 headlightCenter;
    float4 carForward;
    float4 carRight;
    float4 underbody;
    float4 footprint;
    row_major float4x4 spotLightViewProj[2];
};

static const float3 kLampColor = float3(1,.54f,.26f); // около 3300 К

float LampStrength(int i, float3 direction, float d2)
{
    // Вдоль дороги оптика шире. Растягиваем сечение до расчёта угла,
    // но для закона обратных квадратов оставляем физическое расстояние.
    float3 axis = lampAxes[i].direction;
    float along = dot(direction.xz, float2(-axis.z,axis.x) * 4.13f);
    float cosine = -dot(direction,axis) * rsqrt(max(.4f,1-.56f*along*along));
    float cone = smoothstep(.47f,.87f,cosine);
    return lamps[i].w * cone * (1-smoothstep(100,324,d2)) * 52 / d2;
}
