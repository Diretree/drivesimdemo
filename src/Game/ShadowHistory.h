#pragma once

#include <Engine/Graphics/Buffers.h>
#include <Engine/Graphics/Device.h>
#include <DirectXMath.h>
#include <array>

namespace game {

// История только видимости солнца, не цвета сцены.
class ShadowHistory
{
public:
    bool Init(dsim::gfx::Device& device);
    void Resize(dsim::gfx::Device& device);
    void Invalidate() { valid_ = false; }
    void Begin(dsim::gfx::Device& device, const DirectX::XMMATRIX& viewProjection,
               const DirectX::XMFLOAT3& eye, const DirectX::XMFLOAT3& sun,
               int cameraMode, bool shadows, float deltaTime, const DirectX::XMFLOAT4& carSphere);
    void End();

private:
    dsim::gfx::ConstantBuffer constants_;
    std::array<dsim::ComPtr<ID3D11Texture2D>, 2> shadows_, depths_;
    std::array<dsim::ComPtr<ID3D11RenderTargetView>, 2> shadowTargets_, depthTargets_;
    std::array<dsim::ComPtr<ID3D11ShaderResourceView>, 2> shadowViews_, depthViews_;
    DirectX::XMFLOAT4X4 previous_ {};
    DirectX::XMFLOAT4X4 current_ {};
    DirectX::XMFLOAT3 previousEye_ {};
    DirectX::XMFLOAT3 previousForward_ {};
    DirectX::XMFLOAT3 previousSun_ {};
    float previousProjectionScale_ = 0;
    int previousMode_ = -1;
    unsigned int previousIndex_ = 0;
    bool valid_ = false;
    bool shadowsActive_ = false;
};

} // namespace game
