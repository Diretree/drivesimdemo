#pragma once

#include <Engine/Graphics/ComPtr.h>

#include <d3d11.h>
#include <string>

namespace dsim::gfx {

// Цветовые карты обычно в sRGB, данные (нормали, шероховатость) — линейные.
enum class TextureColorSpace { kSrgb, kLinear };

// PNG/JPG -> RGBA8-текстура, SRV, цепочка mipmap и sampler.
class Texture
{
public:
    bool LoadFromFile(ID3D11Device* device, ID3D11DeviceContext* context,
                      const std::wstring& path, TextureColorSpace colorSpace,
                      UINT anisotropy = 1);
    // Одноразовый проход при загрузке, до установки состояния первого кадра.
    bool BakeDetailMap(ID3D11Device* device, ID3D11DeviceContext* context,
                       ID3D11VertexShader* fullscreen, ID3D11PixelShader* generator);

    [[nodiscard]] ID3D11ShaderResourceView* View() const { return view_.Get(); }
    [[nodiscard]] ID3D11SamplerState* Sampler() const { return sampler_.Get(); }

private:
    bool CreateMipChain(ID3D11Device* device, ID3D11DeviceContext* context,
                        ID3D11Texture2D* texture, UINT anisotropy);
    ComPtr<ID3D11ShaderResourceView> view_;
    ComPtr<ID3D11SamplerState> sampler_;
};

} // namespace dsim::gfx
