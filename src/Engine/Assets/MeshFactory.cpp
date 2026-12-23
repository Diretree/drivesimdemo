#include "MeshFactory.h"

#include <algorithm>
#include <cmath>

namespace dsim {
namespace {

// Одна грань куба: нормаль + 4 вершины по часовой... нет — против часовой,
// если смотреть на грань снаружи (см. соглашение в MeshFactory.h).
struct CubeFace
{
    DirectX::XMFLOAT3 normal;
    DirectX::XMFLOAT3 corners[4];
};

// «Развёртка» куба: каждая грань начинается с нижнего-левого угла,
// как его видит наблюдатель снаружи. Координаты уже в диапазоне -0.5..0.5,
// то есть сторона куба равна 1.
constexpr CubeFace kCubeFaces[6] = {
    // +Z (передняя грань, смотрит на нас при yaw=0 орбитальной камеры)
    { { 0.0f, 0.0f, 1.0f },
      { { -0.5f, -0.5f, 0.5f }, { 0.5f, -0.5f, 0.5f },
        { 0.5f, 0.5f, 0.5f },  { -0.5f, 0.5f, 0.5f } } },
    // -Z (задняя)
    { { 0.0f, 0.0f, -1.0f },
      { { 0.5f, -0.5f, -0.5f }, { -0.5f, -0.5f, -0.5f },
        { -0.5f, 0.5f, -0.5f }, { 0.5f, 0.5f, -0.5f } } },
    // +X (правая)
    { { 1.0f, 0.0f, 0.0f },
      { { 0.5f, -0.5f, 0.5f }, { 0.5f, -0.5f, -0.5f },
        { 0.5f, 0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f } } },
    // -X (левая)
    { { -1.0f, 0.0f, 0.0f },
      { { -0.5f, -0.5f, -0.5f }, { -0.5f, -0.5f, 0.5f },
        { -0.5f, 0.5f, 0.5f },  { -0.5f, 0.5f, -0.5f } } },
    // +Y (верхняя)
    { { 0.0f, 1.0f, 0.0f },
      { { -0.5f, 0.5f, 0.5f }, { 0.5f, 0.5f, 0.5f },
        { 0.5f, 0.5f, -0.5f }, { -0.5f, 0.5f, -0.5f } } },
    // -Y (нижняя)
    { { 0.0f, -1.0f, 0.0f },
      { { -0.5f, -0.5f, -0.5f }, { 0.5f, -0.5f, -0.5f },
        { 0.5f, -0.5f, 0.5f },  { -0.5f, -0.5f, 0.5f } } },
};

} // namespace

std::unique_ptr<Mesh> MeshFactory::CreateCube()
{
    auto mesh = std::make_unique<Mesh>();
    auto& vertices = mesh->GetVertices();
    auto& indices = mesh->GetIndices();

    // UV каждой вершины квада: (0,0) нижний-левый .. (1,1) верхний-правый.
    // Для M2 UV не используются (нет текстур), но заполняем сразу —
    // формат .dsmesh и шейдер их ожидают.
    constexpr DirectX::XMFLOAT2 kFaceUV[4] = {
        { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f },
    };

    for (const CubeFace& face : kCubeFaces) {
        const uint32_t baseIndex = static_cast<uint32_t>(vertices.size());

        for (uint32_t corner = 0; corner < 4; ++corner) {
            MeshVertex vertex {};
            vertex.position = face.corners[corner];
            vertex.normal = face.normal; // у грани одна нормаль на все вершины
            vertex.uv = kFaceUV[corner];
            vertices.push_back(vertex);
        }

        // Квад из двух треугольников «веером» от вершины 0: (0,1,2) и (0,2,3).
        // Порядок обхода — против часовой снаружи (см. соглашение выше).
        indices.push_back(baseIndex + 0);
        indices.push_back(baseIndex + 1);
        indices.push_back(baseIndex + 2);
        indices.push_back(baseIndex + 0);
        indices.push_back(baseIndex + 2);
        indices.push_back(baseIndex + 3);
    }

    return mesh; // GPU-буферы создаст вызывающий код через Mesh::Upload
}

std::unique_ptr<Mesh> MeshFactory::CreatePlane()
{
    auto mesh = std::make_unique<Mesh>();
    auto& vertices = mesh->GetVertices();
    auto& indices = mesh->GetIndices();

    // Квад в плоскости XZ (y = 0). Порядок вершин выбран так, чтобы
    // нормаль по правилу правой руки (v1-v0)×(v2-v0) была +Y:
    //   e1 = (0,0,1), e2 = (1,0,1) -> e1×e2 = (0,1,0). Проверено.
    constexpr DirectX::XMFLOAT3 kPositions[4] = {
        { -0.5f, 0.0f, -0.5f },
        { -0.5f, 0.0f,  0.5f },
        {  0.5f, 0.0f,  0.5f },
        {  0.5f, 0.0f, -0.5f },
    };
    constexpr DirectX::XMFLOAT2 kUV[4] = {
        { 0.0f, 0.0f }, { 0.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, 0.0f },
    };

    const DirectX::XMFLOAT3 kNormal { 0.0f, 1.0f, 0.0f };
    for (uint32_t i = 0; i < 4; ++i) {
        MeshVertex vertex {};
        vertex.position = kPositions[i];
        vertex.normal = kNormal;
        vertex.uv = kUV[i];
        vertices.push_back(vertex);
    }

    indices.insert(indices.end(), { 0, 1, 2, 0, 2, 3 });
    return mesh;
}

std::unique_ptr<Mesh> MeshFactory::CreateSphere(uint32_t sectorCount,
                                                uint32_t stackCount)
{
    // Защита от вырожденных параметров (0 делений — не меш).
    // Скобки вокруг std::max: windows.h определяет макросы min/max,
    // который иначе «съел» бы имя std::max( -> C2589.
    sectorCount = (std::max)(sectorCount, 3u);
    stackCount = (std::max)(stackCount, 2u);

    auto mesh = std::make_unique<Mesh>();
    auto& vertices = mesh->GetVertices();
    auto& indices = mesh->GetIndices();

    constexpr float kRadius = 0.5f;
    constexpr float kPi = 3.14159265f;

    // «Сетка» на поверхности сферы: (stackCount+1) строк × (sectorCount+1)
    // столбцов. phi идёт от 0 (северный полюс, +Y) до π (южный),
    // theta — вокруг оси Y. Последняя строка/столбец дублируют первые —
    // это шов для UV (у шва разные текстурные координаты, вершины не сливаем).
    for (uint32_t stack = 0; stack <= stackCount; ++stack) {
        const float phi = kPi * static_cast<float>(stack) /
                          static_cast<float>(stackCount);
        for (uint32_t sector = 0; sector <= sectorCount; ++sector) {
            const float theta = 2.0f * kPi * static_cast<float>(sector) /
                                static_cast<float>(sectorCount);

            MeshVertex vertex {};
            // Левосторонняя ориентация: theta=0 -> +Z, рост theta -> к +X.
            vertex.position = DirectX::XMFLOAT3 {
                kRadius * std::sin(phi) * std::sin(theta),
                kRadius * std::cos(phi),
                kRadius * std::sin(phi) * std::cos(theta),
            };
            // Нормаль сферы = нормализованный радиус-вектор (центр в нуле),
            // поэтому просто позиция, делённая на радиус.
            vertex.normal = DirectX::XMFLOAT3 {
                std::sin(phi) * std::sin(theta),
                std::cos(phi),
                std::sin(phi) * std::cos(theta),
            };
            vertex.uv = DirectX::XMFLOAT2 {
                static_cast<float>(sector) / static_cast<float>(sectorCount),
                1.0f - static_cast<float>(stack) / static_cast<float>(stackCount),
            };
            vertices.push_back(vertex);
        }
    }

    // Квады между соседними узлами сетки — по два треугольника.
    // Порядок (v00, v10, v11) + (v00, v11, v01) — против часовой снаружи:
    // проверка правилом правой руки на экваторе (phi=π/2, theta≈0) даёт
    // нормаль ~+Z, т.е. наружу. У полюсов треугольники вырождаются
    // (две вершины совпадают) — растеризатор их молча отбрасывает.
    const uint32_t rowSize = sectorCount + 1;
    for (uint32_t stack = 0; stack < stackCount; ++stack) {
        for (uint32_t sector = 0; sector < sectorCount; ++sector) {
            const uint32_t v00 = stack * rowSize + sector;
            const uint32_t v01 = v00 + 1;          // следующий столбец, та же строка
            const uint32_t v10 = v00 + rowSize;    // следующая строка
            const uint32_t v11 = v10 + 1;

            indices.push_back(v00);
            indices.push_back(v10);
            indices.push_back(v11);
            indices.push_back(v00);
            indices.push_back(v11);
            indices.push_back(v01);
        }
    }

    return mesh;
}

} // namespace dsim