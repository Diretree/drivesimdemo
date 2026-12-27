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
void Sprig(dsim::Mesh& mesh, XMVECTOR root, XMVECTOR dir, float angle, float length, bool folded)
{
    const auto x = XMVector3Normalize(XMVector3Cross(dir, g_XMIdentityR1));
    const auto side = x * std::cos(angle) + XMVector3Cross(dir, x) * std::sin(angle);
    const auto top = root + dir * length;
    const auto w = side * (0.50f * length);
    // Вблизи сгибаем две половины вокруг черенка, сохраняя его точку крепления.
    // На дальнем плане тот же рисунок занимает лишь два треугольника на сторону.
    const auto fold = XMVector3Cross(dir, side) * (folded ? 0.21f * length : 0.f);
    auto& indices = mesh.GetIndices();
    const int panels = folded ? 2 : 1;
    for (int i = 0; i <= panels; ++i) {
        const float u = static_cast<float>(i) / panels;
        const float s = 2 * u - 1;
        const auto offset = w * s + fold * std::abs(s);
        const auto normal = dir + side * (0.65f * s);
        const auto k = mesh.GetVertexCount();
        Vertex(mesh, root + offset, normal, u, 0);
        Vertex(mesh, top + offset, normal, u, 1);
        if (i == panels) break;
        indices.insert(indices.end(), {k,k+2,k+3, k,k+3,k+1, k,k+3,k+2, k,k+1,k+3});
    }
}
} // namespace

void BuildTree(dsim::Mesh& wood, dsim::Mesh& forks, dsim::Mesh& crown, dsim::Mesh& detail,
               Species species)
{
    using namespace DirectX;
    const bool birch = species == Species::kBirch;
    std::mt19937 rng(birch ? 1602 : 1601);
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
        // С одной стороны ветви короче, как у деревьев в тени соседей.
        const float shape = 1 + 0.18f * std::cos(azimuth);
        const float spread = (1.35f + unit(rng)) * (1 - t*t) * (birch ? 1.65f : 1.f) * shape;
        const auto elbow = start + radial * (0.61f * spread) + trunk(0.74f + 0.89f * unit(rng));
        Limb(wood, start, elbow, 0.11f - 0.07f*t, 0.048f, 7);
        for (int fork = -1; fork <= 1; ++fork) {
            const auto tip = elbow + radial * (0.39f * spread) + lateral * (fork * 0.72f)
                           + trunk((1.1f + unit(rng)) * (1 - 0.6f*t) - (birch ? 1.2f : 0));
            Limb(forks, elbow, tip, 0.048f, 0.012f, 5);
            for (int j = 0; j < 8; ++j) {
                const float a = j * 2.39996f + unit(rng);
                const auto dir = XMVector3Normalize(radial * (0.28f + std::cos(a))
                    + lateral * std::sin(a) + trunk(1.7f * unit(rng) - (birch ? 1.45f : 0.32f)));
                const auto root = XMVectorLerp(elbow, tip, 0.35f + 0.65f * unit(rng));
                const float roll = unit(rng) * XM_PI;
                const bool close = j >= 4;
                Sprig(close ? detail : crown, root, dir, roll, 0.70f + unit(rng) * 0.58f, close);
            }
        }
    }
}

void BuildShrub(dsim::Mesh& mesh)
{
    using namespace DirectX;
    std::mt19937 rng(1603);
    std::uniform_real_distribution<float> unit(0, 1);
    for (int i = 0; i < 125; ++i) {
        const float a = i * 2.39996f;
        const auto axis = XMVectorSet(std::cos(a), 0, std::sin(a), 0);
        const float radius = 0.54f * std::sqrt(unit(rng));
        const auto root = axis * radius + g_XMIdentityR1 * (unit(rng) * (0.55f - 0.52f * radius));
        const float roll = unit(rng) * XM_PI;
        const auto dir = XMVector3Normalize(axis * (radius + 0.1f)
            + XMVector3Cross(axis, g_XMIdentityR1) * (unit(rng) - 0.5f)
            + g_XMIdentityR1 * (unit(rng) - 0.18f));
        Sprig(mesh, root, dir, roll, 0.34f + unit(rng) * 0.35f, true);
    }
}

void BuildGrass(dsim::Mesh& base, dsim::Mesh& detail)
{
    using namespace DirectX;
    std::mt19937 rng(1604);
    std::uniform_real_distribution<float> unit(0, 1);
    // Участок радиусом 70 см. V служит весом ветра: корень остаётся на земле.
    for (int i = 0; i < 480; ++i) {
        // На среднем плане остаётся слой более широких травинок.
        const bool coarse = i < 105;
        auto& mesh = coarse ? base : detail;
        const float a = unit(rng) * XM_2PI, b = unit(rng) * XM_2PI;
        const float r = 0.7f * std::sqrt(unit(rng));
        const auto root = XMVectorSet(r * std::cos(a), -0.01f, r * std::sin(a), 0);
        const auto side = XMVectorSet(std::cos(b), 0, std::sin(b), 0);
        const auto tilt = XMVector3Cross(side, g_XMIdentityR1);
        const float height = (0.08f + unit(rng) * 0.19f) * (1 - 0.85f * r*r);
        const auto tip = root + g_XMIdentityR1 * height + tilt * (0.12f * unit(rng));
        const auto k = mesh.GetVertexCount();
        const float halfWidth = coarse ? 0.010f : 0.005f;
        Vertex(mesh, root - side * halfWidth, g_XMIdentityR1 + tilt, 0, 0);
        Vertex(mesh, root + side * halfWidth, g_XMIdentityR1 + tilt, 1, 0);
        Vertex(mesh, tip, g_XMIdentityR1, 0.5f, 1);
        auto& indices = mesh.GetIndices();
        indices.insert(indices.end(), {k,k+1,k+2, k,k+2,k+1});
    }
}
} // namespace game
