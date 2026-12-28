#include "TemporalHistory.h"

#include <Engine/Core/HrCheck.h>
#include <cmath>

namespace game {

bool TemporalHistory::Init(dsim::gfx::Device& device, const std::wstring& shaderDir)
{
    if (!shader_.LoadFromFile(device.D3DDevice(), shaderDir + L"\\temporal.frag.cso") ||
        !constants_.Create(device.D3DDevice(), device.Context(), 16)) return false;
    Resize(device);
    return true;
}

void TemporalHistory::Resize(dsim::gfx::Device& device)
{
    valid_ = false;
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = device.Width();
    desc.Height = device.Height();
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    for (size_t i = 0; i < textures_.size(); ++i) {
        views_[i].Reset();
        targets_[i].Reset();
        textures_[i].Reset();
        ID3D11Texture2D* texture = nullptr;
        DSIM_REQUIRE(device.D3DDevice()->CreateTexture2D(&desc, nullptr, &texture));
        textures_[i].Attach(texture);
        ID3D11RenderTargetView* target = nullptr;
        DSIM_REQUIRE(device.D3DDevice()->CreateRenderTargetView(texture, nullptr, &target));
        targets_[i].Attach(target);
        ID3D11ShaderResourceView* view = nullptr;
        DSIM_REQUIRE(device.D3DDevice()->CreateShaderResourceView(texture, nullptr, &view));
        views_[i].Attach(view);
    }
}

ID3D11ShaderResourceView* TemporalHistory::Resolve(dsim::gfx::Device& device,
    ID3D11VertexShader* fullscreen, ID3D11RasterizerState* rasterizer,
    ID3D11DepthStencilState* depth, const DirectX::XMMATRIX& viewProjection,
    DirectX::XMFLOAT2 jitter)
{
    DirectX::XMFLOAT4X4 current;
    DirectX::XMStoreFloat4x4(&current, viewProjection);
    // Пока нет векторов движения, история пригодна только при неподвижной камере.
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col)
            if (std::abs(current.m[row][col] - previous_.m[row][col]) > 0.000001f) valid_ = false;

    struct Constants { float offsetX, offsetY, weight, padding; };
    // История хранится на стабильной сетке, а на неё сдвигается текущий кадр.
    const Constants data {jitter.x / device.Width(),
                          jitter.y / device.Height(),
                          valid_ ? 0.85f : 0.0f, 0};
    constants_.Update(&data, sizeof(data));
    const unsigned int next = 1 - previousIndex_;
    auto* context = device.Context();
    // Сначала отвязываем потенциальное чтение прошлого кадра, затем RTV.
    ID3D11ShaderResourceView* empty[] = {nullptr, nullptr};
    context->PSSetShaderResources(2, 2, empty);
    auto* target = targets_[next].Get();
    context->OMSetRenderTargets(1, &target, nullptr);
    const D3D11_VIEWPORT viewport {0, 0, static_cast<float>(device.Width()),
                                   static_cast<float>(device.Height()), 0, 1};
    context->RSSetViewports(1, &viewport);
    ID3D11ShaderResourceView* sources[] = {device.HdrSceneView(), views_[previousIndex_].Get()};
    context->PSSetShaderResources(2, 2, sources);
    auto* sampler = device.PostSampler();
    context->PSSetSamplers(2, 1, &sampler);
    auto* buffer = constants_.Get();
    context->PSSetConstantBuffers(2, 1, &buffer);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(fullscreen, nullptr, 0);
    context->PSSetShader(shader_.Get(), nullptr, 0);
    context->RSSetState(rasterizer);
    context->OMSetDepthStencilState(depth, 0);
    context->Draw(3, 0);
    context->PSSetShaderResources(2, 2, empty);
    previousIndex_ = next;
    previous_ = current;
    valid_ = true;
    return views_[next].Get();
}

} // namespace game
