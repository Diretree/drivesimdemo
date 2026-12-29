#include "impostor.hlsli"

TreeVertex main(VertexInput unused, InstanceInput tree, uint id : SV_VertexID, out float treeBaseY : TEXCOORD15)
{
    TreeVertex o;
    float2 uv = float2(id & 1, id >> 1);
    float3 origin = tree.row3.xyz;
    treeBaseY = origin.y;
    float3 view = debugMode < 0 ? toLight : cameraPosition - origin;
    float3 localView = float3(dot(view, tree.n0.xyz), dot(view, tree.n1.xyz), dot(view, tree.n2.xyz));
    bool overhead = localView.y > 1.5f * length(localView.xz);
    float2 dir = overhead ? float2(0, 1) : normalize(localView.xz);
    float sector = floor(atan2(dir.x, dir.y) * (16 / 6.2831853f) + 0.5f);
    float4 frame = tree.surface; // ширина, высота, центр, первый слой
    o.uv = float3(uv, frame.w + (overhead ? 16 : sector + (sector < 0 ? 16 : 0)));
    float3 right = -dir.y * tree.row0.xyz + dir.x * tree.row2.xyz;
    float3 offset = (uv.x - 0.5f) * frame.x * (overhead ? tree.row0.xyz : right);
    offset += frame.z * tree.row1.xyz + (0.5f - uv.y) *
        (overhead ? frame.x * tree.row2.xyz : frame.y * tree.row1.xyz);
    // Та же фаза M16 и предыдущий ветер для векторов движения TAA.
    VertexInput v;
    v.position = offset;
    v.normal = 0;
    v.uv = uv;
    float4x4 world = float4x4(1,0,0,0, 0,1,0,0, 0,0,1,0, origin,1);
    float4 weights = float4(-1, 0, 1, overhead ? .4f : 1-uv.y);
    float4 p = TransformPosition(v, world, 22, wind.xy, weights);
    float4 prev = TransformPosition(v, world, 22, prevWind.xy, weights);
    o.position = mul(p, viewProj);
    o.worldY = p.y;
    o.current = mul(p, currViewProjNoJitter).xyw;
    o.previous = mul(prev, prevViewProjNoJitter).xyw;
    o.n0 = tree.n0.xyz;
    o.n1 = tree.n1.xyz;
    o.n2 = tree.n2.xyz;
    o.tintFade = tree.color;
    o.material = tree.material;
    return o;
}
