#pragma once

#include <Engine/Graphics/Buffers.h>
#include <Engine/Graphics/Device.h>
#include <Engine/Graphics/Shaders.h>
#include <DirectXMath.h>
#include <array>

namespace game {

// Две пары цвета и линейной глубины для репроекции по Velocity.
class TemporalHistory
{
public:
    bool Init(dsim::gfx::Device& device, const std::wstring& shaderDir);
    void Resize(dsim::gfx::Device& device);
    void Invalidate() { valid_ = false; previousIndex_ = 0; }
    ID3D11ShaderResourceView* Resolve(dsim::gfx::Device& device,
        ID3D11VertexShader* fullscreen, ID3D11RasterizerState* rasterizer,
        ID3D11DepthStencilState* depth, const DirectX::XMMATRIX& viewProjection,
        DirectX::XMFLOAT2 jitter, bool debugMask);

private:
    dsim::gfx::PixelShader shader_;
    dsim::gfx::ConstantBuffer constants_;
    std::array<dsim::ComPtr<ID3D11Texture2D>, 2> textures_;
    std::array<dsim::ComPtr<ID3D11RenderTargetView>, 2> targets_;
    std::array<dsim::ComPtr<ID3D11ShaderResourceView>, 2> views_;
    std::array<dsim::ComPtr<ID3D11Texture2D>, 2> depthTextures_;
    std::array<dsim::ComPtr<ID3D11RenderTargetView>, 2> depthTargets_;
    std::array<dsim::ComPtr<ID3D11ShaderResourceView>, 2> depthViews_;
    DirectX::XMFLOAT4X4 previous_ {};
    unsigned int previousIndex_ = 0;
    bool valid_ = false;
};

} // namespace game
