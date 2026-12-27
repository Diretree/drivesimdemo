#include "EngineSound.h"

#include <Engine/Core/HrCheck.h>
#include <Engine/Core/Log.h>
#include <Engine/Graphics/ComPtr.h>

#include <xaudio2.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <random>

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
    std::array<float, 4 * kSampleRate> windSamples {}, rainSamples {};
    using Voice = std::unique_ptr<IXAudio2SourceVoice, DestroyVoice>;
    Voice motor, wind, rain;
    float pitch = 0.45f;
    float volume = 0;
    float windVolume = 0;
    float rainVolume = 0;

    void StartLoop(Voice& voice, const auto& data)
    {
        const WAVEFORMATEX format {WAVE_FORMAT_IEEE_FLOAT, 1, kSampleRate,
                                   kSampleRate * sizeof(float), sizeof(float), 32, 0};
        IXAudio2SourceVoice* source = nullptr;
        DSIM_REQUIRE(audio->CreateSourceVoice(&source, &format, 0, 4.f));
        voice.reset(source);
        XAUDIO2_BUFFER buffer {};
        buffer.AudioBytes = static_cast<UINT32>(sizeof(data));
        buffer.pAudioData = reinterpret_cast<const BYTE*>(data.data());
        buffer.LoopCount = XAUDIO2_LOOP_INFINITE;
        DSIM_REQUIRE(voice->SubmitSourceBuffer(&buffer));
        DSIM_REQUIRE(voice->SetVolume(0));
        DSIM_REQUIRE(voice->Start());
    }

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
        // Из одного шума выделяем низкий гул воздуха и более высокую
        // полосу для дождя. Случайные короткие всплески имитируют капли.
        std::minstd_rand random(17);
        std::uniform_real_distribution<float> noise(-1, 1);
        float low = 0, mid = 0, splash = 0;
        for (size_t i = 0; i < rainSamples.size(); ++i) {
            const float sample = noise(random);
            low = std::lerp(low, sample, 0.035f);
            mid = std::lerp(mid, sample, 0.42f);
            splash = noise(random) > 0.997f ? 0.58f : splash * 0.985f;
            windSamples[i] = low;
            rainSamples[i] = (mid - low) * (0.25f + splash);
        }
        StartLoop(motor, samples);
        StartLoop(wind, windSamples);
        StartLoop(rain, rainSamples);
    }
};

EngineSound::EngineSound() = default;
EngineSound::~EngineSound() = default;

void EngineSound::Init()
{
    try {
        output_ = std::make_unique<Output>();
        output_->Start();
        // Применяем сохранённую громкость (M12): Init может вызываться после
        // загрузки settings.ini, когда значение уже задано.
        SetMasterVolume(masterVolume_);
        LogWrite(LogLevel::Info, "XAudio2: engine, wind and rain loops started");
    } catch (const std::runtime_error& error) {
        output_.reset();
        LogWrite(LogLevel::Warn, std::string("Engine sound disabled: ") + error.what());
    }
}

void EngineSound::SetMasterVolume(float volume)
{
    masterVolume_ = std::clamp(volume, 0.f, 1.f);
    // Mastering voice — общий тракт всех голосов: один SetVolume громче,
    // чем умножать уровень у каждого источника отдельно.
    if (output_ && output_->master && FAILED(output_->master->SetVolume(masterVolume_))) {
        LogWrite(LogLevel::Warn, "XAudio2: master volume update failed");
    }
}

void EngineSound::Update(float rpm, float speed, bool accelerating, float rain, bool audible, float deltaTime)
{
    if (!output_) return;
    auto& out = *output_;
    const float weight = 1 - std::exp(-18 * deltaTime); // сглаживаем переходы за ~55 мс
    out.pitch = std::lerp(out.pitch, std::clamp(rpm / kReferenceRpm, 0.45f, 4.f), weight);
    const float gain = accelerating ? 0.22f : 0.09f;
    out.volume = audible ? std::lerp(out.volume, gain, weight) : 0;
    // Уровень ветра достигает максимума при 108 км/ч. Погода меняется мягче мотора.
    const float wind = 0.02f + 0.05f * rain + 0.33f * (std::min)(std::abs(speed) / 30.f, 1.f);
    const float fade = 1 - std::exp(-4 * deltaTime);
    out.windVolume = audible ? std::lerp(out.windVolume, wind, fade) : 0;
    out.rainVolume = audible ? std::lerp(out.rainVolume, 0.22f * rain, fade) : 0;
    if (FAILED(out.motor->SetFrequencyRatio(out.pitch)) || FAILED(out.motor->SetVolume(out.volume)) ||
        FAILED(out.wind->SetVolume(out.windVolume)) || FAILED(out.rain->SetVolume(out.rainVolume))) {
        LogWrite(LogLevel::Warn, "XAudio2: voice update failed");
        output_.reset();
    }
}

} // namespace dsim
