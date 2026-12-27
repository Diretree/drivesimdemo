#include "Vegetation.h"

#include <cmath>
#include <random>

namespace game {
namespace {
using namespace DirectX;

void Vertex(dsim::Mesh& mesh, XMVECTOR p, XMVECTOR n, float u, float v)
{
    dsim::MeshVertex vertex {};
    XMStoreFloat3(&vertex.position, p);
    XMStoreFloat3(&vertex.normal, XMVector3Normalize(n));
    vertex.uv = {u, v};
    mesh.GetVertices().push_back(vertex);
}

// Два кольца с общим направлением оси. Дублируем шов U для обёртки коры.
void Limb(dsim::Mesh& mesh, XMVECTOR a, XMVECTOR b, float base, float tip, int sides)
{
    const auto axis = XMVector3Normalize(b - a);
    const auto x = XMVector3Normalize(XMVector3Cross(axis, g_XMIdentityR2));
    const auto z = XMVector3Cross(axis, x);
    const auto first = mesh.GetVertexCount();
    for (int j = 0; j <= sides; ++j) {
        const float u = static_cast<float>(j) / sides;
        const auto n = x * std::cos(XM_2PI * u) + z * std::sin(XM_2PI * u);
        Vertex(mesh, a + n * base, n, u, XMVectorGetY(a));
        Vertex(mesh, b + n * tip, n, u, XMVectorGetY(b));
        if (j == sides) break;
        const auto k = first + 2 * j;
        auto& indices = mesh.GetIndices();
        indices.insert(indices.end(), {k, k+2, k+1, k+1, k+2, k+3});
    }
}

// Двусторонняя веточка. Нормали направляем от центра пучка к краям,
// чтобы освещение не выдавало плоские прямоугольники.
void Sprig(dsim::Mesh& mesh, XMVECTOR root, XMVECTOR dir, float angle, float length)
{
    const auto x = XMVector3Normalize(XMVector3Cross(dir, g_XMIdentityR1));
    const auto side = x * std::cos(angle) + XMVector3Cross(dir, x) * std::sin(angle);
    const auto top = root + dir * length;
    const auto w = side * (0.50f * length);
    const auto k = mesh.GetVertexCount();
    Vertex(mesh, root - w, dir - side, 0, 0);
    Vertex(mesh, root + w, dir + side, 1, 0);
    Vertex(mesh, top + w, dir + side, 1, 1);
    Vertex(mesh, top - w, dir - side, 0, 1);
    auto& indices = mesh.GetIndices();
    indices.insert(indices.end(), {k,k+1,k+2, k,k+2,k+3, k,k+2,k+1, k,k+3,k+2});
}
} // namespace

void BuildPoplar(dsim::Mesh& wood, dsim::Mesh& crown, dsim::Mesh& detail)
{
    using namespace DirectX;
    std::mt19937 rng(1601);
    std::uniform_real_distribution<float> unit(0, 1);
    // Утолщённое основание, высокий штамб и сужение к макушке.
    const auto trunk = [](float y) { return XMVectorSet(0, y, 0, 0); };
    Limb(wood, trunk(0), trunk(0.6f), 0.48f, 0.32f, 16);
    Limb(wood, trunk(0.6f), trunk(4), 0.32f, 0.25f, 16);
    Limb(wood, trunk(4), trunk(15), 0.25f, 0.04f, 16);
    // Золотой угол распределяет ветви по спирали без явных рядов.
    for (int i = 0; i < 40; ++i) {
        const float t = i / 40.f;
        const float azimuth = i * 2.39996f + 0.35f * unit(rng);
        const auto radial = XMVectorSet(std::cos(azimuth), 0, std::sin(azimuth), 0);
        const auto lateral = XMVector3Cross(radial, g_XMIdentityR1);
        const auto start = trunk(3.1f + 11.6f * t);
        const float spread = (1.35f + unit(rng)) * (1 - t*t);
        const auto elbow = start + radial * (0.61f * spread) + trunk(1.15f);
        Limb(wood, start, elbow, 0.11f - 0.07f*t, 0.048f, 7);
        for (int fork = -1; fork <= 1; ++fork) {
            const auto tip = elbow + radial * (0.39f * spread) + lateral * (fork * 0.72f)
                           + trunk((1.1f + unit(rng)) * (1 - 0.6f*t));
            Limb(wood, elbow, tip, 0.048f, 0.012f, 5);
            for (int j = 0; j < 8; ++j) {
                const float a = j * 2.39996f + unit(rng);
                const auto dir = XMVector3Normalize(radial * (0.28f + std::cos(a))
                    + lateral * std::sin(a) + trunk(1.7f * unit(rng) - 0.32f));
                const auto root = XMVectorLerp(elbow, tip, 0.35f + 0.65f * unit(rng));
                const float roll = unit(rng) * XM_PI;
                Sprig(j < 5 ? crown : detail, root, dir, roll, 0.73f + unit(rng) * 0.57f);
            }
        }
    }
}
} // namespace game
