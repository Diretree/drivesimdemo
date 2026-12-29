#include "Game.h"
#include <Engine/Core/HrCheck.h>
#include <cmath>

namespace game {
namespace {
constexpr UINT kFaces = 6;
constexpr UINT kSkySlot = 24; // t12…t23 заняты текстурами грунта
constexpr UINT kTransmissionSlot = kSkySlot + 3;
constexpr UINT kLevels = 7; // 64…1, соответствует GlossySky
constexpr UINT kSide = 1u << (kLevels-1);
struct CubePass {
    UINT face;
    float roughness;
    UINT diffuse, bake;
};
}

void Atmosphere::Target::Create(ID3D11Device* device, UINT w, UINT h, UINT levels)
{
    width = w;
    height = h;
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = w;
    desc.Height = h;
    desc.ArraySize = levels ? kFaces : 1;
    desc.MipLevels = levels ? levels : 1;
    desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (levels) desc.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;
    ID3D11Texture2D* raw = nullptr;
    DSIM_REQUIRE(device->CreateTexture2D(&desc, nullptr, &raw));
    dsim::ComPtr<ID3D11Texture2D> texture;
    texture.Attach(raw);
    D3D11_SHADER_RESOURCE_VIEW_DESC srv {};
    srv.Format = desc.Format;
    srv.ViewDimension = levels ? D3D11_SRV_DIMENSION_TEXTURECUBE : D3D11_SRV_DIMENSION_TEXTURE2D;
    if (levels) srv.TextureCube.MipLevels = levels;
    else srv.Texture2D.MipLevels = 1;
    ID3D11ShaderResourceView* resource = nullptr;
    DSIM_REQUIRE(device->CreateShaderResourceView(raw, &srv, &resource));
    view.Attach(resource);
    slices.resize(desc.ArraySize * desc.MipLevels);
    for (UINT i = 0; i < slices.size(); ++i) {
        D3D11_RENDER_TARGET_VIEW_DESC target {};
        target.Format = desc.Format;
        target.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
        target.Texture2DArray.ArraySize = 1;
        target.Texture2DArray.FirstArraySlice = i % desc.ArraySize;
        target.Texture2DArray.MipSlice = i / desc.ArraySize;
        ID3D11RenderTargetView* rtv = nullptr;
        DSIM_REQUIRE(device->CreateRenderTargetView(raw, levels ? &target : nullptr, &rtv));
        slices[i].Attach(rtv);
    }
}

bool Atmosphere::Init(dsim::gfx::Device& device, const std::wstring& directory)
{
    auto* gpu = device.D3DDevice();
    transmission_.Create(gpu, 256, 64);
    multiple_.Create(gpu, 32, 32);
    skyView_.Create(gpu, 192, 108);
    source_.Create(gpu, kSide, kSide, 1);
    diffuse_.Create(gpu, 16, 16, 1);
    glossy_.Create(gpu, kSide, kSide, kLevels);
    return cubePass_.Create(gpu, device.Context(), sizeof(CubePass)) &&
        transmissionShader_.LoadFromFile(gpu, directory + L"\\transmittance.frag.cso") &&
        multipleShader_.LoadFromFile(gpu, directory + L"\\multiple.frag.cso") &&
        viewShader_.LoadFromFile(gpu, directory + L"\\sky-view.frag.cso") &&
        filterShader_.LoadFromFile(gpu, directory + L"\\ibl.frag.cso");
}

void Atmosphere::Update(dsim::gfx::Device& device, const FrameConstants& frame,
                        ID3D11Buffer* constants, float dt, ID3D11VertexShader* fullscreen,
                        ID3D11PixelShader* sky, ID3D11RasterizerState* solid)
{
    using namespace DirectX;
    elapsed_ += dt;
    const auto turn = [&](const XMFLOAT3& previous) {
        return XMVectorGetX(XMVector3Length(XMLoadFloat3(&frame.toSun) - XMLoadFloat3(&previous)));
    };
    const bool heightChanged = std::abs(frame.cameraPosition.y-altitude_) >= 1.f;
    const bool refresh = !ready_ || elapsed_ >= 0.5f || turn(lastIblSun_) >= 0.01f ||
        std::abs(frame.wind.w-storm_) >= 0.05f || clouds_ != frame.cloudsEnabled || heightChanged;
    const bool updateView = !ready_ || heightChanged || turn(lastSun_) > 0.0005f ||
        (refresh && turn(lastSun_) > 0);
    auto* ctx = device.Context();
    auto* sampler = device.PostSampler();
    ctx->PSSetSamplers(5, 1, &sampler);
    if (updateView || refresh) {
        ID3D11ShaderResourceView* empty[6] {};
        ctx->PSSetShaderResources(kSkySlot, 6, empty);
        ctx->IASetInputLayout(nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(fullscreen, nullptr, 0);
        ctx->PSSetConstantBuffers(0, 1, &constants);
        ctx->RSSetState(solid);
        ctx->OMSetBlendState(nullptr, nullptr, UINT_MAX);
        const auto draw = [&](const Target& target, ID3D11PixelShader* shader, UINT slice = 0) {
            const UINT mip = slice/kFaces;
            const D3D11_VIEWPORT viewport {0, 0, float(target.width >> mip), float(target.height >> mip), 0, 1};
            ctx->RSSetViewports(1, &viewport);
            auto* rtv = target.slices[slice].Get();
            ctx->OMSetRenderTargets(1, &rtv, nullptr);
            ctx->PSSetShader(shader, nullptr, 0);
            ctx->Draw(3, 0);
        };
        const auto bind = [&](const Target& target, UINT slot) {
            ctx->OMSetRenderTargets(0, nullptr, nullptr);
            auto* view = target.view.Get();
            ctx->PSSetShaderResources(slot, 1, &view);
        };
        if (updateView) {
            if (!ready_) draw(transmission_, transmissionShader_.Get());
            bind(transmission_, kTransmissionSlot);
            if (!ready_) draw(multiple_, multipleShader_.Get());
            bind(multiple_, kTransmissionSlot + 1);
            draw(skyView_, viewShader_.Get());
            lastSun_ = frame.toSun;
            altitude_ = frame.cameraPosition.y;
        }
        bind(skyView_, kSkySlot);
        if (refresh) {
            auto* pass = cubePass_.Get();
            ctx->PSSetConstantBuffers(3, 1, &pass);
            const auto renderCube = [&](const Target& target, bool bake, bool diffuse) {
                for (UINT i = 0; i < target.slices.size(); ++i) {
                    CubePass data {i%kFaces, float(i/kFaces)/(kLevels-1), diffuse, bake};
                    cubePass_.Update(&data, sizeof(data));
                    draw(target, bake ? sky : filterShader_.Get(), i);
                }
            };
            renderCube(source_, true, false);
            bind(source_, kTransmissionSlot + 2);
            renderCube(diffuse_, false, true);
            renderCube(glossy_, false, false);
            ctx->OMSetRenderTargets(0, nullptr, nullptr);
            CubePass reset {};
            cubePass_.Update(&reset, sizeof(reset));
            elapsed_ = 0;
            lastIblSun_ = frame.toSun;
            storm_ = frame.wind.w;
            clouds_ = frame.cloudsEnabled;
            ready_ = true;
        }
        ctx->PSSetShaderResources(kTransmissionSlot, 3, empty);
    }
    ID3D11ShaderResourceView* views[] = {skyView_.view.Get(), diffuse_.view.Get(), glossy_.view.Get()};
    ctx->PSSetShaderResources(kSkySlot, 3, views);
}
} // namespace game
