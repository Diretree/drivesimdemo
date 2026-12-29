cbuffer CubePass : register(b3)
{
    uint face;
    float roughness;
    uint diffusePass;
    uint bakeSky;
};

float3 CubeDirection(float2 uv)
{
    float2 p = uv * 2 - 1;
    float3 v;
    if (face == 0) v = float3(1,-p.y,-p.x);
    else if (face == 1) v = float3(-1,-p.y,p.x);
    else if (face == 2) v = float3(p.x,1,p.y);
    else if (face == 3) v = float3(p.x,-1,-p.y);
    else if (face == 4) v = float3(p.x,-p.y,1);
    else v = float3(-p.x,-p.y,-1);
    return normalize(v);
}
