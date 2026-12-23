#pragma once

// Меши: статическая геометрия — вершины + индексы треугольников + GPU-буферы.
//
// Формат вершины (MeshVertex) совпадает с бинарным форматом .dsmesh
// (docs/ARCHITECTURE.md, раздел 5): position(3xf32) + normal(3xf32) + uv(2xf32)
// = 32 байта. Нормали нужны для освещения (M3), UV — для текстур (M3);
// заполняем их сразу, чтобы не переделывать геометрию потом.
//
// Меши создаёт MeshFactory (процедурно) или MeshIO (из файла, M2.3),
// затем один раз загружается на GPU через Upload().

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <d3d11.h>

#include <Engine/Graphics/Buffers.h>

#include <DirectXMath.h>

#include <cstdint>
#include <vector>

namespace dsim {

// Вершина сцены — должна совпадать с VertexInput в mesh.vert.hlsl
// и с D3D11_INPUT_ELEMENT_DESC в Game.cpp (смещения 0/12/24, stride 32).
struct MeshVertex
{
    DirectX::XMFLOAT3 position; // 12 байт — вершина в локальном пространстве объекта
    DirectX::XMFLOAT3 normal;   // 12 байт — внешняя нормаль (для освещения)
    DirectX::XMFLOAT2 uv;       //  8 байт — текстурные координаты (0..1)
    // Итого: 32 байта, выравнивание 4 — padding не требуется.
};

class Mesh
{
public:
    // Загружает CPU-данные (vertices_/indices_) в GPU-буферы.
    // Вызывается один раз после наполнения меша (фабрикой или загрузчиком).
    bool Upload(ID3D11Device* device);

    [[nodiscard]] uint32_t GetVertexCount() const { return static_cast<uint32_t>(vertices_.size()); }
    [[nodiscard]] uint32_t GetIndexCount() const { return static_cast<uint32_t>(indices_.size()); }

    [[nodiscard]] ID3D11Buffer* GetVertexBuffer() const { return vertexBuffer_.Get(); }
    [[nodiscard]] ID3D11Buffer* GetIndexBuffer() const { return indexBuffer_.Get(); }

    // Доступ к CPU-данным для наполнения (MeshFactory / MeshIO).
    std::vector<MeshVertex>& GetVertices() { return vertices_; }
    std::vector<uint32_t>& GetIndices() { return indices_; }

    // Конст-доступ (например, для сериализации в MeshIO::Save).
    [[nodiscard]] const std::vector<MeshVertex>& GetVertices() const { return vertices_; }
    [[nodiscard]] const std::vector<uint32_t>& GetIndices() const { return indices_; }

private:
    std::vector<MeshVertex> vertices_;
    std::vector<uint32_t> indices_;

    gfx::VertexBuffer vertexBuffer_;
    gfx::IndexBuffer indexBuffer_;
};

} // namespace dsim