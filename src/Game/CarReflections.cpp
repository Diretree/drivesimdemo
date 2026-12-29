#include "Game.h"

#include <Engine/Core/HrCheck.h>

#include <cmath>

namespace game {
namespace {
// 256 текселей на 90°: детали квартала различимы даже в боковом стекле.
constexpr UINT kSide = 256;
constexpr UINT kFaces = 6;
}

void Game::InitCarReflections()
{
    auto* device = device_.D3DDevice();
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = desc.Height = kSide;
    desc.ArraySize = kFaces;
    desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    desc.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE | D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ID3D11Texture2D* raw = nullptr;
    const auto create = [&](auto& resource, auto& faces) {
        desc.ArraySize = static_cast<UINT>(faces.size());
        DSIM_REQUIRE(device->CreateTexture2D(&desc, nullptr, &raw));
        dsim::ComPtr<ID3D11Texture2D> cube;
        cube.Attach(raw);
        D3D11_SHADER_RESOURCE_VIEW_DESC srv {};
        srv.Format = desc.Format;
        if (desc.ArraySize == kFaces) {
            srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE;
            srv.TextureCube.MipLevels = UINT_MAX;
        } else {
            srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY;
            srv.TextureCubeArray.MipLevels = UINT_MAX;
            srv.TextureCubeArray.NumCubes = desc.ArraySize / kFaces;
        }
        ID3D11ShaderResourceView* view = nullptr;
        DSIM_REQUIRE(device->CreateShaderResourceView(cube.Get(), &srv, &view));
        resource.Attach(view);
        for (UINT face = 0; face < desc.ArraySize; ++face) {
            D3D11_RENDER_TARGET_VIEW_DESC target {};
            target.Format = desc.Format;
            target.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
            target.Texture2DArray.ArraySize = 1;
            target.Texture2DArray.FirstArraySlice = face;
            ID3D11RenderTargetView* rtv = nullptr;
            DSIM_REQUIRE(device->CreateRenderTargetView(cube.Get(), &target, &rtv));
            faces[face].Attach(rtv);
        }
    };
    create(environmentView_, environmentFaces_);
    create(facadeView_, facadeFaces_);

    // Грани отрисовываются по очереди, им достаточно общей карты глубины.
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    desc.MiscFlags = 0;
    dsim::ComPtr<ID3D11Texture2D> depth;
    DSIM_REQUIRE(device->CreateTexture2D(&desc, nullptr, &raw));
    depth.Attach(raw);
    ID3D11DepthStencilView* dsv = nullptr;
    DSIM_REQUIRE(device->CreateDepthStencilView(depth.Get(), nullptr, &dsv));
    environmentDepth_.Attach(dsv);
}

void Game::RenderCarReflections(const FrameConstants& frame)
{
    using namespace DirectX;
    const auto body = simulation_->GetPose().body;
    // Точка съёмки у нижнего края окон. Оси куба всегда мировые.
    const auto eye = body.r[3] + body.r[1] * 0.5f;
    const auto distance = XMVectorGetX(XMVector3Length(eye - XMLoadFloat3(&probePosition_)));
    const auto sunDelta = XMVectorGetX(XMVector3Length(XMLoadFloat3(&frame.toSun) - XMLoadFloat3(&probeSun_)));
    // Сброс машины и резкая смена погоды требуют сразу всех направлений.
    const float stormDelta = std::abs(frame.wind.w - probeStorm_);
    const float wetDelta = std::abs(frame.wetRoad - probeWetness_);
    const bool reset = !environmentReady_ || distance > 4 || sunDelta > 0.1f ||
                       stormDelta > 0.25f || wetDelta > 0.25f || frame.cloudsEnabled != probeClouds_;
    const bool bake = std::abs(frame.lampPower - facadePower_) > .12f ||
        std::abs(frame.wetRoad - facadeWetness_) > .25f || std::abs(frame.wind.w - facadeStorm_) > .25f ||
        XMVectorGetX(XMVector3Length(XMLoadFloat3(&frame.toSun) - XMLoadFloat3(&facadeSun_))) > .12f ||
        frame.cloudsEnabled != probeClouds_;
    if (reset) nextFace_ = 0;
    if (nextFace_ == 0) {
        // На стоянке не обновляем карту из-за вибрации подвески или поворота камеры.
        // Плавные переходы обновляют по грани, даже если автомобиль стоит.
        if (!bake && !reset && distance < 0.05f && sunDelta < 0.002f && stormDelta < 0.025f &&
            wetDelta < 0.025f && frame.wind.z - probeTravel_ < 3.f) return;
        XMStoreFloat3(&probePosition_, eye);
        probeSun_ = frame.toSun;
        probeStorm_ = frame.wind.w;
        probeWetness_ = frame.wetRoad;
        probeTravel_ = frame.wind.z;
        probeClouds_ = frame.cloudsEnabled;
    }

    auto* context = device_.Context();
    ID3D11ShaderResourceView* empty = nullptr;
    context->PSSetShaderResources(11, 1, &empty);
    const D3D11_VIEWPORT viewport {0, 0, kSide, kSide, 0, 1};
    context->RSSetViewports(1, &viewport);
    // Порядок D3D11: +X, -X, +Y, -Y, +Z, -Z. На полюсах меняется «верх».
    constexpr XMFLOAT3 kDirections[] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    constexpr XMFLOAT3 kUps[] = {{0,1,0},{0,1,0},{0,0,-1},{0,0,1},{0,1,0},{0,1,0}};
    const auto projection = XMMatrixPerspectiveFovLH(XM_PIDIV2, 1, 0.2f, 600.f);
    FrameConstants capture = frame;
    capture.probeCapture = 1;
    const auto drawFace = [&](UINT face, ID3D11RenderTargetView* target) {
        capture.viewProj = XMMatrixLookToLH(XMLoadFloat3(&capture.cameraPosition), XMLoadFloat3(&kDirections[face]),
                                            XMLoadFloat3(&kUps[face])) * projection;
        capture.invViewProj = XMMatrixInverse(nullptr, capture.viewProj);
        frameConstants_.Update(&capture, sizeof(capture));
        context->OMSetRenderTargets(1, &target, environmentDepth_.Get());
        context->ClearDepthStencilView(environmentDepth_.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
        DrawSky();
        DrawScene(capture, true);
    };
    if (bake) {
        context->PSSetShaderResources(32, 1, &empty);
        for (size_t j = 0; j < facades_.size(); ++j) {
            const auto& [wall, front] = facades_[j];
            if (wall.z <= 0) continue;
            // Та же точка отсчёта, что и в FacadeReflection.
            capture.cameraPosition = {wall.x + front.x*3, wall.w, wall.y + front.y*3};
            UpdateStreetLights(capture);
            for (UINT face = 0; face < kFaces; ++face)
                drawFace(face, facadeFaces_[j*kFaces + face].Get());
        }
        context->OMSetRenderTargets(0, nullptr, nullptr);
        context->GenerateMips(facadeView_.Get());
        UpdateStreetLights(frame);
        facadeSun_ = frame.toSun;
        facadePower_ = frame.lampPower;
        facadeWetness_ = frame.wetRoad;
        facadeStorm_ = frame.wind.w;
    }
    capture.cameraPosition = probePosition_;
    for (UINT i = 0; i < (reset ? kFaces : 1u); ++i) {
        drawFace(nextFace_, environmentFaces_[nextFace_].Get());
        nextFace_ = (nextFace_ + 1) % kFaces;
    }
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->GenerateMips(environmentView_.Get());
    environmentReady_ = true;
}

} // namespace game
