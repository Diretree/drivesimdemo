#pragma once

#include <Engine/Graphics/Buffers.h>
#include <Engine/Graphics/Device.h>
#include <Engine/Graphics/Shaders.h>
#include <DirectXMath.h>
#include <string>
#include <vector>

namespace game {
struct FrameConstants;

class Atmosphere
{
public:
    bool Init(dsim::gfx::Device& device, const std::wstring& directory);
    void Update(dsim::gfx::Device& device, const FrameConstants& frame, ID3D11Buffer* constants,
                float dt, ID3D11VertexShader* fullscreen, ID3D11PixelShader* sky,
                ID3D11RasterizerState* solid);

private:
    struct Target {
        void Create(ID3D11Device* device, UINT width, UINT height, UINT levels = 0);
        dsim::ComPtr<ID3D11ShaderResourceView> view;
        std::vector<dsim::ComPtr<ID3D11RenderTargetView>> slices;
        UINT width = 0, height = 0;
    };
    Target transmission_, multiple_, skyView_, source_, diffuse_, glossy_;
    dsim::gfx::PixelShader transmissionShader_, multipleShader_, viewShader_, filterShader_;
    dsim::gfx::ConstantBuffer cubePass_;
    DirectX::XMFLOAT3 lastSun_ {}, lastIblSun_ {};
    float elapsed_ = 0, altitude_ = 0, storm_ = 0, clouds_ = 0;
    bool ready_ = false;
};
} // namespace game
