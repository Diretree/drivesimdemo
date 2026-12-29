// Геометрический проход сохраняет материал и нормаль без вычисления света.
#include "surface.hlsli"
Texture2D sprigDetail : register(t102);

SurfaceData main(VertexOutput input, float treeBaseY : TEXCOORD15, out float2 velocity : SV_Target4)
{
    // Делим после интерполяции. В UV ось Y направлена вниз, сдвиг +0.5 сокращается.
    velocity = 0;
    if (input.prevClipXYW.z > 0 && input.currClipXYW.z > 0) {
        const float2 currNdc = input.currClipXYW.xy / input.currClipXYW.z;
        const float2 prevNdc = input.prevClipXYW.xy / input.prevClipXYW.z;
        velocity = clamp((currNdc - prevNdc) * float2(0.5f, -0.5f), -65504.f, 65504.f);
    }
    if (input.surface.x >= 22 && input.surface.x <= 24 && input.surface.w != 0)
        TreeTransition(input.position.xy, abs(input.surface.w), input.surface.w < 0);
    SurfaceData surface = ReadSurface(input);
    if (input.surface.x >= 22 && input.surface.x <= 24 && surface.material.w == 0) {
        // Высота над основанием в метрах; тот же градиент у импосторов.
        float crown = smoothstep(2.0f, 9.0f, input.worldPosition.y - treeBaseY);
        surface.albedo.rgb *= lerp(0.65f, 1.0f, crown);
        float4 detail = sprigDetail.Sample(albedoSampler, input.uv);
        float3 dx = ddx(input.worldPosition), dy = ddy(input.worldPosition);
        float2 du = ddx(input.uv), dv = ddy(input.uv);
        float det = du.x*dv.y-du.y*dv.x;
        float3 tangent = dx*dv.y-dy*du.y;
        float3 bitangent = dy*du.x-dx*dv.x;
        float2 slope = detail.xy*2-1;
        float scale = sign(det)*rsqrt(max(1e-18f, max(dot(tangent,tangent), dot(bitangent,bitangent))));
        surface.normal.xyz = normalize(surface.normal.xyz*detail.z +
            scale*(slope.x*tangent+slope.y*bitangent));
        surface.albedo.rgb *= BranchTint(input.canopy.y);
        surface.material.xyz = float3(0, clamp(detail.a, .80f, .88f), input.canopy.x);
    }
    return surface;
}
