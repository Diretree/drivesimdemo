#include "ShadowHistory.h"

#include <Engine/Core/HrCheck.h>

#include <algorithm>
#include <cmath>

namespace game {

struct ShadowHistoryConstants {
    DirectX::XMMATRIX transform;
    float enabled, active, feedback, pad;
    DirectX::XMFLOAT4 carSphere;
};

bool ShadowHistory::Init(dsim::gfx::Device& device)
{
    if (!constants_.Create(device.D3DDevice(), device.Context(), sizeof(ShadowHistoryConstants))) return false;
    Resize(device);
    return true;
}

void ShadowHistory::Resize(dsim::gfx::Device& device)
{
    valid_ = false;
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = device.Width();
    desc.Height = device.Height();
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    const auto create = [&](DXGI_FORMAT format, auto& textures, auto& targets, auto& views) {
        desc.Format = format;
        for (size_t i = 0; i < textures.size(); ++i) {
            views[i].Reset();
            targets[i].Reset();
            textures[i].Reset();
            ID3D11Texture2D* texture = nullptr;
            DSIM_REQUIRE(device.D3DDevice()->CreateTexture2D(&desc, nullptr, &texture));
            textures[i].Attach(texture);
            ID3D11RenderTargetView* target = nullptr;
            DSIM_REQUIRE(device.D3DDevice()->CreateRenderTargetView(texture, nullptr, &target));
            targets[i].Attach(target);
            ID3D11ShaderResourceView* view = nullptr;
            DSIM_REQUIRE(device.D3DDevice()->CreateShaderResourceView(texture, nullptr, &view));
            views[i].Attach(view);
        }
    };
    create(DXGI_FORMAT_R16_FLOAT, shadows_, shadowTargets_, shadowViews_);
    create(DXGI_FORMAT_R32_FLOAT, depths_, depthTargets_, depthViews_);
}

void ShadowHistory::Begin(dsim::gfx::Device& device, const DirectX::XMMATRIX& viewProjection,
                          const DirectX::XMFLOAT3& eye, const DirectX::XMFLOAT3& sun,
                          int cameraMode, bool shadows, float deltaTime, const DirectX::XMFLOAT4& carSphere)
{
    constexpr float kCutDistance = 5.f;
    const float dx = eye.x - previousEye_.x, dy = eye.y - previousEye_.y, dz = eye.z - previousEye_.z;
    DirectX::XMStoreFloat4x4(&current_, viewProjection);
    // У перспективной матрицы четвёртый столбец задаёт направление взгляда;
    // длина первого столбца не зависит от поворота камеры и задаёт FOV.
    const DirectX::XMFLOAT3 forward {current_._14, current_._24, current_._34};
    const float projectionScale = std::sqrt(current_._11*current_._11 + current_._21*current_._21 +
                                            current_._31*current_._31);
    const float directionDot = forward.x*previousForward_.x + forward.y*previousForward_.y +
                               forward.z*previousForward_.z;
    // Поворот более чем на 45° за кадр или скачок FOV — смена ракурса.
    constexpr float kCutDirectionDot = 0.7071f;
    constexpr float kSunCutDot = 0.99939f; // примерно 2°: резкая перемотка суток
    // Допуск больше субпиксельного TAA-сдвига, но меньше смены FOV камеры.
    constexpr float kProjectionTolerance = 0.01f;
    if (!shadows || cameraMode != previousMode_ || dx*dx + dy*dy + dz*dz > kCutDistance*kCutDistance)
        valid_ = false;
    if (valid_ && (directionDot < kCutDirectionDot ||
                   std::abs(projectionScale - previousProjectionScale_) > kProjectionTolerance ||
                   sun.x*previousSun_.x + sun.y*previousSun_.y + sun.z*previousSun_.z < kSunCutDot))
        valid_ = false;
    const auto previousMatrix = DirectX::XMLoadFloat4x4(&previous_);
    // Время затухания 45 мс не зависит от частоты кадров.
    constexpr float kResponseSeconds = 0.045f;
    const float feedback = std::exp(-std::clamp(deltaTime, 0.001f, 0.1f) / kResponseSeconds);
    const ShadowHistoryConstants data {valid_ ? DirectX::XMMatrixInverse(nullptr, viewProjection) * previousMatrix
                                 : DirectX::XMMatrixIdentity(),
                          valid_ ? 1.f : 0.f, 1.f, feedback, 0.f, carSphere};
    constants_.Update(&data, sizeof(data));
    auto* context = device.Context();
    ID3D11ShaderResourceView* empty[] = {nullptr, nullptr};
    context->PSSetShaderResources(6, 2, empty);
    const unsigned int next = 1 - previousIndex_;
    const float clearShadow[4] = {1, 0, 0, 0};
    const float clearDepth[4] = {1, 0, 0, 0};
    context->ClearRenderTargetView(shadowTargets_[next].Get(), clearShadow);
    context->ClearRenderTargetView(depthTargets_[next].Get(), clearDepth);
    device.BeginLighting(shadowTargets_[next].Get(), depthTargets_[next].Get());
    ID3D11ShaderResourceView* history[] = {depthViews_[previousIndex_].Get(), shadowViews_[previousIndex_].Get()};
    context->PSSetShaderResources(6, 2, history);
    auto* mask = device.TemporalMaskView();
    context->PSSetShaderResources(12, 1, &mask);
    auto* buffer = constants_.Get();
    context->PSSetConstantBuffers(2, 1, &buffer);
    previousEye_ = eye;
    previousForward_ = forward;
    previousSun_ = sun;
    previousProjectionScale_ = projectionScale;
    previousMode_ = cameraMode;
    shadowsActive_ = shadows;
}

void ShadowHistory::End()
{
    previousIndex_ = 1 - previousIndex_;
    previous_ = current_;
    valid_ = shadowsActive_;
}

} // namespace game
