#include "Shaders.h"

#include <Engine/Core/HrCheck.h>
#include <Engine/Core/Log.h>

#include <fstream>

namespace dsim::gfx {
namespace {

// Конвертация wide-строки (UTF-16) в UTF-8 — для сообщений об ошибках.
std::string ToUtf8(const std::wstring& text)
{
    if (text.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                         static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        result.data(), size, nullptr, nullptr);
    return result;
}

// Читает бинарный файл целиком в память. Пустой string — ошибка.
bool ReadAllBytes(const std::wstring& path, std::vector<unsigned char>& out)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        return false;
    }
    const std::streamsize size = file.tellg();
    if (size <= 0) {
        return false;
    }
    file.seekg(0, std::ios::beg);

    out.resize(static_cast<size_t>(size));
    return static_cast<bool>(file.read(reinterpret_cast<char*>(out.data()), size));
}

} // namespace

bool VertexShader::LoadFromFile(ID3D11Device* device, const std::wstring& filePath)
{
    if (!ReadAllBytes(filePath, bytecode_)) {
        LogWrite(LogLevel::Error, "Failed to read vertex shader file: " + ToUtf8(filePath));
        return false;
    }

    ID3D11VertexShader* rawShader = nullptr;
    DSIM_REQUIRE(device->CreateVertexShader(bytecode_.data(), bytecode_.size(),
                                            /*pClassInstance=*/nullptr, &rawShader));
    shader_.Attach(rawShader);

    LogWrite(LogLevel::Info, "Vertex shader loaded: " + ToUtf8(filePath));
    return true;
}

bool PixelShader::LoadFromFile(ID3D11Device* device, const std::wstring& filePath)
{
    std::vector<unsigned char> bytecode;
    if (!ReadAllBytes(filePath, bytecode)) {
        LogWrite(LogLevel::Error, "Failed to read pixel shader file: " + ToUtf8(filePath));
        return false;
    }

    ID3D11PixelShader* rawShader = nullptr;
    DSIM_REQUIRE(device->CreatePixelShader(bytecode.data(), bytecode.size(),
                                           /*pClassInstance=*/nullptr, &rawShader));
    shader_.Attach(rawShader);

    LogWrite(LogLevel::Info, "Pixel shader loaded: " + ToUtf8(filePath));
    return true;
}

bool ComputeShader::LoadFromFile(ID3D11Device* device, const std::wstring& filePath)
{
    std::vector<unsigned char> bytecode;
    if (!ReadAllBytes(filePath, bytecode)) {
        LogWrite(LogLevel::Error, "Failed to read compute shader file: " + ToUtf8(filePath));
        return false;
    }
    ID3D11ComputeShader* rawShader = nullptr;
    DSIM_REQUIRE(device->CreateComputeShader(bytecode.data(), bytecode.size(), nullptr, &rawShader));
    shader_.Attach(rawShader);
    return true;
}

bool InputLayout::Create(ID3D11Device* device, const D3D11_INPUT_ELEMENT_DESC* elements,
                         uint32_t elementCount, const void* vertexShaderBytecode,
                         size_t bytecodeSize)
{
    ID3D11InputLayout* rawLayout = nullptr;
    DSIM_REQUIRE(device->CreateInputLayout(elements, elementCount, vertexShaderBytecode,
                                           bytecodeSize, &rawLayout));
    layout_.Attach(rawLayout);
    return true;
}

} // namespace dsim::gfx
