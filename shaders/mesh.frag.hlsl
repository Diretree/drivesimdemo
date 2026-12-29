// Геометрический проход сохраняет материал и нормаль без вычисления света.
#include "surface.hlsli"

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
        surface.material.xy = float2(0, 0.88f);
    }
    return surface;
}
