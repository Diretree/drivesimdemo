#pragma once

#include <Engine/Graphics/ComPtr.h>

#include <d3d11.h>
#include <string>

namespace dsim::gfx {

// Цветовые карты обычно в sRGB, данные (нормали, шероховатость) — линейные.
enum class TextureColorSpace { kSrgb, kLinear };

// PNG/JPG -> RGBA8-текстура, SRV, цепочка mipmap и линейный sampler.
class Texture
{
public:
    bool LoadFromFile(ID3D11Device* device, ID3D11DeviceContext* context,
                      const std::wstring& path, TextureColorSpace colorSpace);

    [[nodiscard]] ID3D11ShaderResourceView* View() const { return view_.Get(); }
    [[nodiscard]] ID3D11SamplerState* Sampler() const { return sampler_.Get(); }

private:
    ComPtr<ID3D11ShaderResourceView> view_;
    ComPtr<ID3D11SamplerState> sampler_;
};

} // namespace dsim::gfx
