// Геометрический проход сохраняет материал и нормаль без вычисления света.
#include "surface.hlsli"

SurfaceData main(VertexOutput input)
{
    return ReadSurface(input);
}
