#pragma once

#include <Engine/Core/HrCheck.h>
#include <Engine/Graphics/ComPtr.h>
#include <DirectXMath.h>
#include <d3d11.h>
#include <array>

namespace dsim {

struct SpotShadowPass
{
    static constexpr UINT kSize = 1024;
    static constexpr UINT kCount = 2;
    static constexpr float kRadius = 22.f;
    static constexpr UINT kSlot = 33;
    std::array<ComPtr<ID3D11DepthStencilView>, kCount> depth;
    ComPtr<ID3D11ShaderResourceView> resource;
    ComPtr<ID3D11RasterizerState> rasterizer;
    std::array<DirectX::XMFLOAT3, kCount> positions {};
    std::array<DirectX::XMMATRIX, kCount> matrices {};
    UINT count = 0;

    void Init(ID3D11Device* device)
    {
        D3D11_TEXTURE2D_DESC desc {};
        desc.Width = desc.Height = kSize;
        desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.ArraySize = kCount;
        desc.Format = DXGI_FORMAT_R32_TYPELESS;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        ID3D11Texture2D* raw = nullptr;
        DSIM_REQUIRE(device->CreateTexture2D(&desc, nullptr, &raw));
        ComPtr<ID3D11Texture2D> texture;
        texture.Attach(raw);
        D3D11_DEPTH_STENCIL_VIEW_DESC dsv {};
        dsv.Format = DXGI_FORMAT_D32_FLOAT;
        dsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
        dsv.Texture2DArray.ArraySize = 1;
        for (UINT i = 0; i < kCount; ++i) {
            dsv.Texture2DArray.FirstArraySlice = i;
            ID3D11DepthStencilView* view = nullptr;
            DSIM_REQUIRE(device->CreateDepthStencilView(texture.Get(), &dsv, &view));
            depth[i].Attach(view);
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC srv {};
        srv.Format = DXGI_FORMAT_R32_FLOAT;
        srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
        srv.Texture2DArray.MipLevels = 1;
        srv.Texture2DArray.ArraySize = kCount;
        ID3D11ShaderResourceView* view = nullptr;
        DSIM_REQUIRE(device->CreateShaderResourceView(texture.Get(), &srv, &view));
        resource.Attach(view);
        D3D11_RASTERIZER_DESC rs {};
        rs.FillMode = D3D11_FILL_SOLID;
        rs.CullMode = D3D11_CULL_BACK;
        rs.DepthClipEnable = TRUE;
        rs.DepthBias = 0; // В CSM уже минимальный ненулевой шаг D32.
        rs.SlopeScaledDepthBias = .4f;
        rs.DepthBiasClamp = .001f;
        ID3D11RasterizerState* state = nullptr;
        DSIM_REQUIRE(device->CreateRasterizerState(&rs, &state));
        rasterizer.Attach(state);
    }

    void SetLight(UINT slice, const DirectX::XMFLOAT4& position, const DirectX::XMFLOAT3& axis)
    {
        using namespace DirectX;
        positions[slice] = {position.x, position.y, position.z};
        const auto eye = XMLoadFloat3(&positions[slice]);
        const auto view = XMMatrixLookAtLH(eye, eye + XMLoadFloat3(&axis), XMVectorSet(0, 0, 1, 0));
        matrices[slice] = view * XMMatrixPerspectiveFovLH(XMConvertToRadians(114.f), 1.f, .8f, 24.f);
    }
};

} // namespace dsim
