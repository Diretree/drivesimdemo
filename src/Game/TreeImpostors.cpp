#define NOMINMAX
#include "Game.h"
#include <Engine/Core/HrCheck.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace game {
bool Game::BakeTreeImpostors()
{
    using namespace DirectX;
    if (!cityLoaded_) return true;
    constexpr UINT kSize = 256, kSides = 16, kViews = kSides + 1;
    constexpr float kPitch = XMConvertToRadians(10.f);
    auto* device = device_.D3DDevice();
    auto* ctx = device_.Context();
    impostors_.reserve(renderObjects_.size() / 4);

    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = desc.Height = kSize;
    desc.SampleDesc.Count = 1;
    desc.ArraySize = 2 * kTreeVariants * kViews;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    dsim::ComPtr<ID3D11Texture2D> arrays[2];
    for (UINT i = 0; i < 2; ++i) {
        desc.Format = i ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        ID3D11Texture2D* texture = nullptr;
        DSIM_REQUIRE(device->CreateTexture2D(&desc, nullptr, &texture));
        arrays[i].Attach(texture);
        ID3D11ShaderResourceView* srv = nullptr;
        DSIM_REQUIRE(device->CreateShaderResourceView(texture, nullptr, &srv));
        (i ? treeNormal_ : treeColor_).Attach(srv);
    }
    D3D11_SAMPLER_DESC sampler {};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    ID3D11SamplerState* state = nullptr;
    DSIM_REQUIRE(device->CreateSamplerState(&sampler, &state));
    treeSampler_.Attach(state);

    desc.ArraySize = desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_D32_FLOAT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    desc.MiscFlags = 0;
    dsim::ComPtr<ID3D11Texture2D> depth;
    ID3D11Texture2D* raw = nullptr;
    DSIM_REQUIRE(device->CreateTexture2D(&desc, nullptr, &raw));
    depth.Attach(raw);
    dsim::ComPtr<ID3D11DepthStencilView> depthView;
    ID3D11DepthStencilView* dsv = nullptr;
    DSIM_REQUIRE(device->CreateDepthStencilView(raw, nullptr, &dsv));
    depthView.Attach(dsv);

    D3D11_VIEWPORT viewport {0, 0, kSize, kSize, 0, 1};
    ctx->RSSetViewports(1, &viewport);
    ctx->RSSetState(rasterizerSolid_.Get());
    ctx->OMSetDepthStencilState(nullptr, 0);
    ctx->OMSetBlendState(nullptr, nullptr, UINT_MAX);
    ctx->IASetInputLayout(inputLayout_.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vertexShader_.Get(), nullptr, 0);
    ctx->PSSetShader(impostorBake_.Get(), nullptr, 0);
    auto* frameBuffer = frameConstants_.Get();
    ctx->VSSetConstantBuffers(0, 1, &frameBuffer);
    for (UINT species = 0; species < treeFrames_.size(); ++species) {
        const auto& maps = species >= kTreeVariants ? birchMaps_ : poplarMaps_;
        const RenderObject* parts[2] {};
        for (const auto& o : renderObjects_) {
            if (o.treeLevel != RenderObject::TreeLevel::kFar || o.treeFrame != species) continue;
            if (o.material.albedoTexture == &maps.wood) parts[0] = &o;
            if (o.material.albedoTexture == &maps.leaves) parts[1] = &o;
        }
        if (!parts[0] && !parts[1]) continue;
        if (!parts[0] || !parts[1]) return false;
        float radius = 0, bottom = 0, top = 0;
        InstanceData instances[2] {};
        for (UINT i = 0; i < 2; ++i) {
            for (const auto& vertex : parts[i]->mesh->GetVertices()) {
                const auto p = vertex.position;
                radius = std::max(radius, std::hypot(p.x, p.z));
                bottom = std::min(bottom, p.y);
                top = std::max(top, p.y);
            }
            auto& data = instances[i];
            data.world = data.worldInvTranspose = data.prevWorld = XMMatrixIdentity();
            data.surface = parts[i]->instance.surface;
        }
        D3D11_MAPPED_SUBRESOURCE mapped {};
        DSIM_REQUIRE(ctx->Map(instanceBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
        std::memcpy(mapped.pData, instances, sizeof(instances));
        ctx->Unmap(instanceBuffer_.Get(), 0);
        // Запас под наклон камеры и фильтрацию крайних текселей.
        const float width = radius * 2.04f;
        const float height = (top-bottom)*std::cos(kPitch) + width*std::sin(kPitch) + 0.2f;
        const float center = (top+bottom)*0.5f;
        // На вертикальном кваде возвращаем высоту, сжатую наклоном камеры запекания.
        treeFrames_[species] = {width, height/std::cos(kPitch), center, static_cast<float>(species*kViews)};
        const auto target = XMVectorSet(0, center, 0, 1);
        for (UINT view = 0; view < kViews; ++view) {
            dsim::ComPtr<ID3D11RenderTargetView> targets[2];
            ID3D11RenderTargetView* rt[2] {};
            for (UINT i = 0; i < 2; ++i) {
                D3D11_RENDER_TARGET_VIEW_DESC slice {};
                slice.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
                slice.Texture2DArray.FirstArraySlice = species*kViews + view;
                slice.Texture2DArray.ArraySize = 1;
                DSIM_REQUIRE(device->CreateRenderTargetView(arrays[i].Get(), &slice, &rt[i]));
                targets[i].Attach(rt[i]);
                constexpr float kClear[4] {};
                ctx->ClearRenderTargetView(rt[i], kClear);
            }
            ctx->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 1, 0);
            ctx->OMSetRenderTargets(2, rt, dsv);
            const bool overhead = view == kSides;
            const float angle = XM_2PI * view / kSides;
            const auto dir = overhead ? g_XMIdentityR1.v :
                XMVectorSet(std::sin(angle)*std::cos(kPitch), std::sin(kPitch),
                            std::cos(angle)*std::cos(kPitch), 0);
            const float span = width + height;
            FrameConstants frame {};
            frame.viewProj = XMMatrixLookAtLH(XMVectorAdd(target, XMVectorScale(dir, span)), target,
                overhead ? g_XMIdentityR2.v : g_XMIdentityR1.v) *
                XMMatrixOrthographicLH(width, overhead ? width : height, 0, 2*span);
            frameConstants_.Update(&frame, sizeof(frame));
            for (UINT i = 0; i < 2; ++i) {
                const auto* mesh = parts[i]->mesh;
                auto* texture = parts[i]->material.albedoTexture;
                auto* srv = texture->View();
                auto* filter = texture->Sampler();
                ctx->PSSetShaderResources(0, 1, &srv);
                ctx->PSSetSamplers(0, 1, &filter);
                ID3D11Buffer* buffers[] = {mesh->GetVertexBuffer(), instanceBuffer_.Get()};
                constexpr UINT kStrides[] = {sizeof(dsim::MeshVertex), sizeof(InstanceData)};
                constexpr UINT kOffsets[] = {0, 0};
                ctx->IASetVertexBuffers(0, 2, buffers, kStrides, kOffsets);
                ctx->IASetIndexBuffer(mesh->GetIndexBuffer(), DXGI_FORMAT_R32_UINT, 0);
                ctx->DrawIndexedInstanced(mesh->GetIndexCount(), 1, 0, 0, i);
            }
        }
    }
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    ctx->GenerateMips(treeColor_.Get());
    ctx->GenerateMips(treeNormal_.Get());
    return true;
}
} // namespace game
