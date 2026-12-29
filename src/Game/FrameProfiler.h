#pragma once

#include <Engine/Graphics/Device.h>
#include <dxgi1_4.h>
#include <chrono>

namespace game {

// Метки ставим в порядке выполнения команд. Пропущенный проход даёт 0 мс.
enum class Pass { kStart, kNear, kMiddle, kDistant, kFar, kSpot, kReflections, kSky, kGeometry,
                  kSsao, kLighting, kVolume, kExposure, kBloom, kPost, kEnd, kCount };

class FrameProfiler
{
public:
    void Init(dsim::gfx::Device& device);
    void BeginUpdate() { update_ = Clock::now(); }
    void BeginRender();
    void Mark(Pass pass);
    void BeforePresent();
    void AfterPresent();
    void Report();
    double SpotMs() const { return spotMs_; }

private:
    using Clock = std::chrono::steady_clock;
    static constexpr size_t kCount = static_cast<size_t>(Pass::kCount);
    struct Slot {
        dsim::ComPtr<ID3D11Query> disjoint;
        std::array<dsim::ComPtr<ID3D11Query>, kCount> stamps;
        std::array<bool, kCount> used {};
        bool pending = false;
        size_t phase = 0;
    };
    bool Collect(Slot& slot);
    double spotMs_ = 0;
    // У драйвера могут оставаться несколько кадров в очереди.
    std::array<Slot, 8> slots_;
    Slot* current_ = nullptr;
    ID3D11DeviceContext* context_ = nullptr;
    dsim::ComPtr<IDXGIAdapter3> adapter_;
    Clock::time_point update_, render_, present_;
    size_t phase_ = 0;
    struct Totals {
        size_t frames = 0, samples = 0, busy = 0, invalid = 0;
        double update = 0, render = 0, present = 0;
        std::array<double, kCount> gpu {};
        UINT64 peak = 0, budget = 0;
    } totals_;
};

} // namespace game
