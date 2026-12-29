#include "Texture.h"

#include <Engine/Core/HrCheck.h>
#include <Engine/Core/Log.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <format>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

// Предупреждения стороннего кода не меняют уровень проверок нашего кода.
#pragma warning(push, 0)
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include <stb_image.h>
#pragma warning(pop)

namespace dsim::gfx {

bool Texture::LoadFromFile(ID3D11Device* device, ID3D11DeviceContext* context,
                           const std::wstring& path, TextureColorSpace colorSpace, UINT anisotropy)
{
    // Читаем через filesystem::path: stb_image не открывает UTF-16 пути Windows.
    std::ifstream file(std::filesystem::path(path), std::ios::binary | std::ios::ate);
    if (!file) {
        LogWrite(LogLevel::Error, "Texture: cannot open " + ToUtf8(path));
        return false;
    }
    const std::streamoff size = file.tellg();
    if (size <= 0 || size > (std::numeric_limits<int>::max)()) {
        LogWrite(LogLevel::Error, "Texture: invalid file size: " + ToUtf8(path));
        return false;
    }
    std::vector<unsigned char> bytes(static_cast<size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), size)) {
        LogWrite(LogLevel::Error, "Texture: cannot read " + ToUtf8(path));
        return false;
    }

    int width = 0;
    int height = 0;
    int channels = 0;
    using ImagePtr = std::unique_ptr<stbi_uc, decltype(&stbi_image_free)>;
    ImagePtr pixels(stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()),
                                          &width, &height, &channels, STBI_rgb_alpha),
                    stbi_image_free);
    if (!pixels) {
        LogWrite(LogLevel::Error, "Texture: decode failed: " + ToUtf8(path));
        return false;
    }
    if (width <= 0 || height <= 0 || width > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
        height > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION) {
        LogWrite(LogLevel::Error, "Texture: unsupported dimensions: " + ToUtf8(path));
        return false;
    }

    // MipLevels=0 создаёт полную цепочку, GENERATE_MIPS разрешает её заполнить.
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = static_cast<UINT>(width);
    desc.Height = static_cast<UINT>(height);
    desc.MipLevels = 0;
    desc.ArraySize = 1;
    // SRV наследует формат текстуры: при выборке sRGB декодируется только RGB.
    desc.Format = colorSpace == TextureColorSpace::kSrgb
        ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;

    UINT support = 0;
    DSIM_REQUIRE(device->CheckFormatSupport(desc.Format, &support));
    if ((support & D3D11_FORMAT_SUPPORT_MIP_AUTOGEN) == 0) {
        LogWrite(LogLevel::Error, "Texture: automatic mipmaps are unsupported");
        return false;
    }

    ID3D11Texture2D* rawTexture = nullptr;
    DSIM_REQUIRE(device->CreateTexture2D(&desc, nullptr, &rawTexture));
    ComPtr<ID3D11Texture2D> texture;
    texture.Attach(rawTexture);
    // После создания DX11 заполняет фактическое число уровней вместо нуля.
    texture->GetDesc(&desc);
    context->UpdateSubresource(texture.Get(), 0, nullptr, pixels.get(),
                               static_cast<UINT>(width) * 4u, 0);
    if (!CreateMipChain(device, context, texture.Get(), std::clamp(anisotropy, 1u, 16u))) return false;
    LogWrite(LogLevel::Info, std::format("Texture loaded: {} ({}x{}, {} mip levels)",
                                         ToUtf8(path), width, height, desc.MipLevels));
    return true;
}

bool Texture::BakeDetailMap(ID3D11Device* device, ID3D11DeviceContext* context,
                            ID3D11VertexShader* fullscreen, ID3D11PixelShader* generator)
{
    // 256 текселей на метр при повторе через 8 м. Линейные данные, без sRGB.
    constexpr UINT kSide = 2048;
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = desc.Height = kSide;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ID3D11Texture2D* raw = nullptr;
    DSIM_REQUIRE(device->CreateTexture2D(&desc, nullptr, &raw));
    ComPtr<ID3D11Texture2D> texture;
    texture.Attach(raw);
    ID3D11RenderTargetView* target = nullptr;
    DSIM_REQUIRE(device->CreateRenderTargetView(raw, nullptr, &target));
    ComPtr<ID3D11RenderTargetView> view;
    view.Attach(target);
    const D3D11_VIEWPORT viewport {0, 0, kSide, kSide, 0, 1};
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, &target, nullptr);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(fullscreen, nullptr, 0);
    context->PSSetShader(generator, nullptr, 0);
    context->Draw(3, 0);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->PSSetShader(nullptr, nullptr, 0);
    return CreateMipChain(device, context, texture.Get(), 16);
}

bool Texture::CreateMipChain(ID3D11Device* device, ID3D11DeviceContext* context,
                             ID3D11Texture2D* texture, UINT anisotropy)
{
    ID3D11ShaderResourceView* rawView = nullptr;
    DSIM_REQUIRE(device->CreateShaderResourceView(texture, nullptr, &rawView));
    ComPtr<ID3D11ShaderResourceView> view;
    view.Attach(rawView);
    context->GenerateMips(view.Get());

    D3D11_SAMPLER_DESC samplerDesc {};
    samplerDesc.Filter = anisotropy > 1 ? D3D11_FILTER_ANISOTROPIC : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    samplerDesc.MaxAnisotropy = anisotropy;
    samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
    ID3D11SamplerState* rawSampler = nullptr;
    DSIM_REQUIRE(device->CreateSamplerState(&samplerDesc, &rawSampler));
    ComPtr<ID3D11SamplerState> sampler;
    sampler.Attach(rawSampler);

    view_ = std::move(view);
    sampler_ = std::move(sampler);
    return true;
}

} // namespace dsim::gfx
