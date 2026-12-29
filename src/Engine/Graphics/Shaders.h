#pragma once

// Загрузка скомпилированных шейдеров (.cso) и input layout.
//
// Шейдеры компилируются утилитой fxc.exe на этапе сборки (см. CMakeLists),
// в рантайме мы только читаем бинарник и создаём COM-объект шейдера.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <d3d11.h>

#include <cstddef>
#include <string>
#include <vector>

#include <Engine/Graphics/ComPtr.h>

namespace dsim::gfx {

// Вершинный шейдер: грузит .cso из файла, хранит байткод
// (он ещё понадобится для создания InputLayout).
class VertexShader
{
public:
    bool LoadFromFile(ID3D11Device* device, const std::wstring& filePath);

    [[nodiscard]] ID3D11VertexShader* Get() const { return shader_.Get(); }
    [[nodiscard]] const void* Bytecode() const { return bytecode_.data(); }
    [[nodiscard]] size_t BytecodeSize() const { return bytecode_.size(); }

private:
    ComPtr<ID3D11VertexShader> shader_;
    std::vector<unsigned char> bytecode_;
};

// Пиксельный шейдер: аналогично VertexShader.
class PixelShader
{
public:
    bool LoadFromFile(ID3D11Device* device, const std::wstring& filePath);

    [[nodiscard]] ID3D11PixelShader* Get() const { return shader_.Get(); }

private:
    ComPtr<ID3D11PixelShader> shader_;
};

class ComputeShader
{
public:
    bool LoadFromFile(ID3D11Device* device, const std::wstring& filePath);
    [[nodiscard]] ID3D11ComputeShader* Get() const { return shader_.Get(); }

private:
    ComPtr<ID3D11ComputeShader> shader_;
};

// Input layout — описание структуры вершин в vertex buffer'е:
// какие семантики шейдера, из каких полей, со смещением.
// Связывает C++-структуру Vertex и вход вершинного шейдера.
class InputLayout
{
public:
    bool Create(ID3D11Device* device, const D3D11_INPUT_ELEMENT_DESC* elements,
                uint32_t elementCount, const void* vertexShaderBytecode,
                size_t bytecodeSize);

    [[nodiscard]] ID3D11InputLayout* Get() const { return layout_.Get(); }

private:
    ComPtr<ID3D11InputLayout> layout_;
};

} // namespace dsim::gfx
