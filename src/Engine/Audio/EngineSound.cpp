#include "EngineSound.h"

#include <Engine/Core/HrCheck.h>
#include <Engine/Core/Log.h>
#include <Engine/Graphics/ComPtr.h>

#include <xaudio2.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace dsim {
namespace {
constexpr int kSampleRate = 48000;
constexpr float kReferenceRpm = 1800;

struct DestroyVoice
{
    void operator()(IXAudio2Voice* voice) const { voice->DestroyVoice(); }
};

struct ComApartment
{
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~ComApartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};
} // namespace

struct EngineSound::Output
{
    // Уничтожаем голос раньше буфера: XAudio2 читает исходные данные по ссылке.
    ComApartment apartment;
    ComPtr<IXAudio2> audio;
    std::unique_ptr<IXAudio2MasteringVoice, DestroyVoice> master;
    std::array<float, kSampleRate> samples {};
    std::unique_ptr<IXAudio2SourceVoice, DestroyVoice> motor;
    float pitch = 0.45f;
    float volume = 0;

    void Start()
    {
        DSIM_REQUIRE(apartment.result);
        IXAudio2* engine = nullptr;
        DSIM_REQUIRE(XAudio2Create(&engine));
        audio.Attach(engine);
        IXAudio2MasteringVoice* destination = nullptr;
        DSIM_REQUIRE(audio->CreateMasteringVoice(&destination));
        master.reset(destination);

        // За секунду 15 полных циклов четырёхтактного двигателя и 60 вспышек.
        // Гармоники моделируют короткий выхлоп, цилиндры слегка различаются.
        constexpr float kTau = 2 * std::numbers::pi_v<float>;
        for (int i = 0; i < kSampleRate; ++i) {
            const float t = kTau * i / kSampleRate;
            const float cycle = t * (kReferenceRpm / 120) + 0.012f * std::sin(7 * t);
            const float pulse = 4 * cycle;
            const float pressure = 1 + 0.15f * std::sin(cycle) + 0.08f * std::cos(2 * cycle);
            samples[i] = pressure * (0.32f * std::sin(pulse) + 0.21f * std::sin(2 * pulse)
                + 0.13f * std::sin(3 * pulse) + 0.08f * std::sin(5 * pulse)
                + 0.045f * std::sin(8 * pulse) + 0.022f * std::sin(13 * pulse));
        }
        const WAVEFORMATEX format {WAVE_FORMAT_IEEE_FLOAT, 1, kSampleRate,
                                   kSampleRate * sizeof(float), sizeof(float), 32, 0};
        IXAudio2SourceVoice* source = nullptr;
        DSIM_REQUIRE(audio->CreateSourceVoice(&source, &format, 0, 4.f));
        motor.reset(source);
        XAUDIO2_BUFFER buffer {};
        buffer.AudioBytes = sizeof(samples);
        buffer.pAudioData = reinterpret_cast<const BYTE*>(samples.data());
        buffer.LoopCount = XAUDIO2_LOOP_INFINITE;
        DSIM_REQUIRE(motor->SubmitSourceBuffer(&buffer));
        DSIM_REQUIRE(motor->SetVolume(0));
        DSIM_REQUIRE(motor->Start());
    }
};

EngineSound::EngineSound() = default;
EngineSound::~EngineSound() = default;

void EngineSound::Init()
{
    try {
        output_ = std::make_unique<Output>();
        output_->Start();
        LogWrite(LogLevel::Info, "XAudio2: engine loop started");
    } catch (const std::runtime_error& error) {
        output_.reset();
        LogWrite(LogLevel::Warn, std::string("Engine sound disabled: ") + error.what());
    }
}

void EngineSound::Update(float rpm, bool accelerating, bool audible, float deltaTime)
{
    if (!output_) return;
    auto& out = *output_;
    const float weight = 1 - std::exp(-18 * deltaTime); // сглаживаем переходы за ~55 мс
    out.pitch = std::lerp(out.pitch, std::clamp(rpm / kReferenceRpm, 0.45f, 4.f), weight);
    const float gain = accelerating ? 0.22f : 0.09f;
    out.volume = audible ? std::lerp(out.volume, gain, weight) : 0;
    if (FAILED(out.motor->SetFrequencyRatio(out.pitch)) || FAILED(out.motor->SetVolume(out.volume))) {
        LogWrite(LogLevel::Warn, "XAudio2: engine voice update failed");
        output_.reset();
    }
}

} // namespace dsim
