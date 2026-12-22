#pragma once

// Буферы на GPU: вершины, индексы, константы (матрицы/цвета для шейдеров).
//
// Все три — тонкие обёртки над ID3D11Buffer с разными параметрами создания:
//   VertexBuffer   — STATIC, данные один раз при создании;
//   IndexBuffer    — STATIC, индексы треугольников;
//   ConstantBuffer — DYNAMIC, обновляется каждый кадр (Map DISCARD).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <d3d11.h>

#include <cstddef>
#include <cstdint>

#include <Engine/Graphics/ComPtr.h>

namespace dsim::gfx {

class VertexBuffer
{
public:
    // Копирует данные в GPU-буфер. stride — размер одной вершины в байтах.
    bool Create(ID3D11Device* device, const void* data, size_t byteSize, uint32_t stride);

    [[nodiscard]] ID3D11Buffer* Get() const { return buffer_.Get(); }

private:
    ComPtr<ID3D11Buffer> buffer_;
};

class IndexBuffer
{
public:
    // indices — массив uint32_t индексов.
    bool Create(ID3D11Device* device, const uint32_t* indices, size_t indexCount);

    [[nodiscard]] ID3D11Buffer* Get() const { return buffer_.Get(); }

private:
    ComPtr<ID3D11Buffer> buffer_;
};

// Per-frame константы для шейдеров (cbuffer в HLSL).
// Обновляется через Map(DISCARD)/memcpy/Unmap — самый быстрый способ
// для данных, которые меняются каждый кадр.
class ConstantBuffer
{
public:
    // byteSize должен совпадать с размером cbuffer в HLSL (кратен 16).
    bool Create(ID3D11Device* device, ID3D11DeviceContext* context, size_t byteSize);

    void Update(const void* data, size_t byteSize);

    [[nodiscard]] ID3D11Buffer* Get() const { return buffer_.Get(); }

private:
    ComPtr<ID3D11Buffer> buffer_;
    ComPtr<ID3D11DeviceContext> context_;
};

} // namespace dsim::gfx