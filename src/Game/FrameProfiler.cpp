#include "FrameProfiler.h"

#include <Engine/Core/HrCheck.h>
#include <Engine/Core/Log.h>
#include <algorithm>
#include <numeric>

namespace game {

void FrameProfiler::Init(dsim::gfx::Device& device)
{
    context_ = device.Context();
    const auto query = [&](D3D11_QUERY type, dsim::ComPtr<ID3D11Query>& target) {
        const D3D11_QUERY_DESC desc {type, 0};
        ID3D11Query* raw = nullptr;
        DSIM_REQUIRE(device.D3DDevice()->CreateQuery(&desc, &raw));
        target.Attach(raw);
    };
    for (auto& slot : slots_) {
        query(D3D11_QUERY_TIMESTAMP_DISJOINT, slot.disjoint);
        for (auto& stamp : slot.stamps) query(D3D11_QUERY_TIMESTAMP, stamp);
    }

    IDXGIDevice* raw = nullptr;
    DSIM_REQUIRE(device.D3DDevice()->QueryInterface(IID_PPV_ARGS(&raw)));
    dsim::ComPtr<IDXGIDevice> dxgi;
    dxgi.Attach(raw);
    IDXGIAdapter* base = nullptr;
    DSIM_REQUIRE(dxgi->GetAdapter(&base));
    dsim::ComPtr<IDXGIAdapter> adapter;
    adapter.Attach(base);
    IDXGIAdapter3* memory = nullptr;
    if (SUCCEEDED(adapter->QueryInterface(IID_PPV_ARGS(&memory)))) adapter_.Attach(memory);
}

bool FrameProfiler::Collect(Slot& slot)
{
    if (!slot.pending) return true;
    constexpr UINT kFlags = D3D11_ASYNC_GETDATA_DONOTFLUSH;
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT info {};
    HRESULT hr = context_->GetData(slot.disjoint.Get(), &info, sizeof(info), kFlags);
    if (hr == S_FALSE) return false;
    std::array<UINT64, kCount> ticks {};
    bool valid = SUCCEEDED(hr) && !info.Disjoint && info.Frequency;
    for (size_t i = 0; valid && i < kCount; ++i) {
        if (i > 0 && !slot.used[i]) {
            ticks[i] = ticks[i-1];
            continue;
        }
        hr = context_->GetData(slot.stamps[i].Get(), &ticks[i], sizeof(UINT64), kFlags);
        if (hr == S_FALSE) return false;
        valid = SUCCEEDED(hr) && (i == 0 || ticks[i] >= ticks[i-1]);
    }
    slot.pending = false;
    if (slot.phase != phase_) return true;
    if (!valid) {
        ++totals_.invalid;
        return true;
    }
    for (size_t i = 1; i < kCount; ++i) {
        const double ms = 1000.0 * (ticks[i]-ticks[i-1]) / info.Frequency;
        totals_.gpu[i] += ms;
        if (i == static_cast<size_t>(Pass::kSpot)) spotMs_ = ms;
    }
    ++totals_.samples;
    return true;
}

void FrameProfiler::BeginRender()
{
    render_ = Clock::now();
    if (adapter_ && totals_.frames % 60 == 0) {
        DXGI_QUERY_VIDEO_MEMORY_INFO info {};
        if (SUCCEEDED(adapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
            totals_.peak = (std::max)(totals_.peak, info.CurrentUsage);
            totals_.budget = info.Budget;
        }
    }
    auto& slot = slots_[totals_.frames % slots_.size()];
    if (!Collect(slot)) {
        ++totals_.busy;
        return; // не ждём GPU и не перезаписываем незавершённый запрос
    }
    current_ = &slot;
    slot.used.fill(false);
    slot.phase = phase_;
    context_->Begin(slot.disjoint.Get());
}

void FrameProfiler::Mark(Pass pass)
{
    if (!current_) return;
    const size_t i = static_cast<size_t>(pass);
    context_->End(current_->stamps[i].Get());
    current_->used[i] = true;
}

void FrameProfiler::BeforePresent()
{
    if (current_) {
        Mark(Pass::kEnd);
        context_->End(current_->disjoint.Get());
        current_->pending = true;
        current_ = nullptr;
    }
    present_ = Clock::now();
}

void FrameProfiler::AfterPresent()
{
    using Ms = std::chrono::duration<double, std::milli>;
    totals_.present += Ms(Clock::now()-present_).count();
    totals_.render += Ms(present_-render_).count();
    totals_.update += Ms(render_-update_).count();
    ++totals_.frames;
}

void FrameProfiler::Report()
{
    for (auto& slot : slots_) Collect(slot);
    const double n = static_cast<double>(totals_.frames);
    if (n > 0) {
        dsim::LogWrite(dsim::LogLevel::Info, std::format(
            "CPU mean ms: update {:.3f}, render {:.3f}, Present {:.3f} ({} frames)",
            totals_.update/n, totals_.render/n, totals_.present/n, totals_.frames));
    }
    if (totals_.budget) {
        constexpr double kMiB = 1024.0 * 1024;
        dsim::LogWrite(dsim::LogLevel::Info, std::format(
            "DXGI local MiB: sampled peak {:.1f}, last budget {:.1f}", totals_.peak/kMiB, totals_.budget/kMiB));
    } else dsim::LogWrite(dsim::LogLevel::Warn, "DXGI local memory unavailable");
    if (totals_.samples) {
        const auto mean = [&](Pass p) { return totals_.gpu[static_cast<size_t>(p)] / totals_.samples; };
        dsim::LogWrite(dsim::LogLevel::Info, std::format(
            "GPU mean ms: total {:.3f}, CSM {:.3f}/{:.3f}/{:.3f}/{:.3f}, spot {:.3f}, reflections {:.3f}, sky {:.3f}, "
            "G-buffer {:.3f}, SSAO {:.3f}, light {:.3f}, volume {:.3f}, exposure {:.3f}, bloom {:.3f}, post {:.3f}, UI {:.3f} "
            "({} samples, {} busy, {} invalid)",
            std::accumulate(totals_.gpu.begin(), totals_.gpu.end(), 0.0)/totals_.samples,
            mean(Pass::kNear), mean(Pass::kMiddle), mean(Pass::kDistant), mean(Pass::kFar),
            mean(Pass::kSpot), mean(Pass::kReflections),
            mean(Pass::kSky), mean(Pass::kGeometry), mean(Pass::kSsao), mean(Pass::kLighting),
            mean(Pass::kVolume), mean(Pass::kExposure), mean(Pass::kBloom), mean(Pass::kPost), mean(Pass::kEnd),
            totals_.samples, totals_.busy, totals_.invalid));
    } else dsim::LogWrite(dsim::LogLevel::Warn, "No valid GPU timestamp samples");
    ++phase_;
    totals_ = {};
}

} // namespace game
