#include "EngineSound.h"
#include "SoundFrame.h"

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
constexpr float kTau = 2 * std::numbers::pi_v<float>;

// Сглаживаем стык шумовых петель за 20 мс без провала громкости.
void BlendLoop(auto& data)
{
    constexpr int kFade = kSampleRate / 50;
    for (int i = 0; i < kFade; ++i) {
        const float angle = kTau * 0.25f * i / kFade;
        const size_t tail = data.size() - kFade + i;
        data[tail] = data[tail] * std::cos(angle) + data[i] * std::sin(angle);
    }
}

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
    std::unique_ptr<IXAudio2SubmixVoice, DestroyVoice> stereo;
    std::array<float, kSampleRate> samples {};
    std::array<float, 4 * kSampleRate> windSamples {}, rainSamples {};
    std::array<float, 4 * kSampleRate> rollingSamples {}, spraySamples {}, groundSamples {};
    std::array<float, 7 * kSampleRate> leafSamples {};
    std::array<float, 11 * kSampleRate> citySamples {};
    std::array<float, 19 * kSampleRate> birdSamples {};
    using Voice = std::unique_ptr<IXAudio2SourceVoice, DestroyVoice>;
    struct Layer
    {
        Voice voice;
        float volume = 0;
        float pan = 0;
    };
    Layer motor, wind, rain, rolling, spray, ground, leaves, city, birds;
    float pitch = 0.45f;

    void StartLoop(Layer& layer, auto& data, bool noise = true)
    {
        const WAVEFORMATEX format {WAVE_FORMAT_IEEE_FLOAT, 1, kSampleRate,
                                   kSampleRate * sizeof(float), sizeof(float), 32, 0};
        IXAudio2SourceVoice* source = nullptr;
        XAUDIO2_SEND_DESCRIPTOR send {0, stereo.get()};
        const XAUDIO2_VOICE_SENDS outputs {1, &send};
        DSIM_REQUIRE(audio->CreateSourceVoice(&source, &format, 0, 4.f, nullptr, &outputs));
        layer.voice.reset(source);
        XAUDIO2_BUFFER buffer {};
        buffer.AudioBytes = static_cast<UINT32>(sizeof(data));
        buffer.pAudioData = reinterpret_cast<const BYTE*>(data.data());
        buffer.LoopCount = XAUDIO2_LOOP_INFINITE;
        if (noise) {
            BlendLoop(data);
            buffer.PlayBegin = kSampleRate / 50;
            buffer.PlayLength = static_cast<UINT32>(data.size()) - buffer.PlayBegin;
            buffer.LoopBegin = buffer.PlayBegin;
            buffer.LoopLength = buffer.PlayLength;
        }
        DSIM_REQUIRE(layer.voice->SubmitSourceBuffer(&buffer));
        DSIM_REQUIRE(layer.voice->SetVolume(0));
        DSIM_REQUIRE(layer.voice->Start());
    }

    bool Mix(Layer& layer, float gain, float weight, float pan = 0)
    {
        layer.volume = std::lerp(layer.volume, gain, weight);
        layer.pan = std::lerp(layer.pan, pan, weight);
        // Равная мощность при повороте камеры. Стереошину XAudio2 сам
        // переводит в фактическое число каналов устройства пользователя.
        const float channels[] = {std::sqrt(1 - layer.pan), std::sqrt(1 + layer.pan)};
        return SUCCEEDED(layer.voice->SetOutputMatrix(stereo.get(), 1, 2, channels)) &&
               SUCCEEDED(layer.voice->SetVolume(layer.volume));
    }

    void MakeAmbience()
    {
        std::minstd_rand random(20);
        std::uniform_real_distribution<float> noise(-1, 1);
        float rumble = 0, tread = 0, hiss = 0, gravel = 0, crunch = 0;
        for (size_t i = 0; i < rollingSamples.size(); ++i) {
            const float sample = noise(random);
            rumble = std::lerp(rumble, sample, 0.018f);
            tread = std::lerp(tread, sample, 0.14f);
            rollingSamples[i] = tread - rumble;
            const float water = noise(random);
            hiss = std::lerp(hiss, water, 0.47f);
            spraySamples[i] = (water - hiss) * (0.7f + 0.2f * std::sin(35.f * i / kSampleRate));
            crunch = noise(random) > 0.989f ? 1.f : crunch * 0.994f;
            gravel = std::lerp(gravel, noise(random), 0.075f);
            groundSamples[i] = gravel * (0.65f + 2.4f * crunch);
        }
        float rustle = 0, flutter = 0;
        for (size_t i = 0; i < leafSamples.size(); ++i) {
            const float t = float(i) / kSampleRate;
            rustle = std::lerp(rustle, noise(random), 0.56f);
            flutter = std::lerp(flutter, rustle, 0.16f);
            leafSamples[i] = (rustle - flutter) * (0.48f + 0.24f * std::sin(3*t) + 0.12f * std::sin(11*t));
        }
        float hum = 0, traffic = 0;
        for (size_t i = 0; i < citySamples.size(); ++i) {
            const float t = float(i) / kSampleRate;
            hum = std::lerp(hum, noise(random), 0.021f);
            traffic = std::lerp(traffic, noise(random), 0.085f);
            const float pass = (t - 4.7f) * 0.85f;
            citySamples[i] = hum + traffic * (0.12f + 0.56f / (1 + pass * pass));
        }
        // Короткие птичьи позывки с изгибом частоты и паузами разной длины.
        for (float start : {0.6f, 0.83f, 3.9f, 8.3f, 8.48f, 8.71f, 15.2f, 15.55f}) {
            const int count = int((0.115f + 0.045f * noise(random)) * kSampleRate);
            const float frequency = 2950 + 850 * noise(random);
            float phase = 0;
            for (int i = 0; i < count; ++i) {
                const float t = float(i) / count;
                const float envelope = std::sin(kTau * 0.5f * t);
                phase += kTau * (frequency + 750 * envelope - 500 * t + 95 * std::sin(32*t)) / kSampleRate;
                birdSamples[int(start * kSampleRate) + i] = envelope * envelope * std::sin(phase);
            }
        }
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
        IXAudio2SubmixVoice* bus = nullptr;
        DSIM_REQUIRE(audio->CreateSubmixVoice(&bus, 2, kSampleRate));
        stereo.reset(bus);

        // За секунду 15 полных циклов четырёхтактного двигателя и 60 вспышек.
        // Гармоники моделируют короткий выхлоп, цилиндры слегка различаются.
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
        MakeAmbience();
        StartLoop(motor, samples, false);
        StartLoop(wind, windSamples);
        StartLoop(rain, rainSamples);
        StartLoop(rolling, rollingSamples);
        StartLoop(spray, spraySamples);
        StartLoop(ground, groundSamples);
        StartLoop(city, citySamples);
        StartLoop(leaves, leafSamples);
        StartLoop(birds, birdSamples, false);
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
        LogWrite(LogLevel::Info, "XAudio2: stereo bus, motor, weather, tires, city, foliage and birds started");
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

void EngineSound::Update(const SoundFrame& frame, float deltaTime)
{
    if (!output_) return;
    auto& out = *output_;
    if (FAILED(out.stereo->SetVolume(frame.audible ? 1.f : 0.f))) {
        LogWrite(LogLevel::Warn, "XAudio2: stereo bus update failed");
        output_.reset();
        return;
    }
    if (!frame.audible) return;
    const float weight = 1 - std::exp(-18 * deltaTime);
    out.pitch = std::lerp(out.pitch, std::clamp(frame.rpm / kReferenceRpm, 0.45f, 4.f), weight);
    const float gain = frame.vehicle * (frame.accelerating ? 0.22f : 0.09f);
    const float speed = (std::min)(std::abs(frame.speed) / 30.f, 1.f);
    const float wind = 0.02f + 0.05f * frame.rain + 0.26f * speed * frame.vehicle;
    const float fade = 1 - std::exp(-4 * deltaTime);
    const float roll = frame.Rolling();
    const float tirePitch = 0.62f + 0.8f * speed;
    const float city = frame.city.Gain() * (0.045f + 0.077f * frame.daylight);
    const float leaves = frame.leaves.Gain() * (0.055f + 0.09f * frame.gust);
    if (FAILED(out.motor.voice->SetFrequencyRatio(out.pitch)) ||
        FAILED(out.rolling.voice->SetFrequencyRatio(tirePitch)) ||
        FAILED(out.ground.voice->SetFrequencyRatio(tirePitch)) ||
        !out.Mix(out.motor, gain, weight) || !out.Mix(out.wind, wind, fade) ||
        !out.Mix(out.rain, 0.22f * frame.rain, fade) ||
        !out.Mix(out.rolling, 0.22f * roll * frame.pavement, weight) ||
        !out.Mix(out.spray, 0.18f * frame.Spray(), weight) ||
        !out.Mix(out.ground, 0.31f * roll * frame.ground, weight) ||
        !out.Mix(out.city, city, fade, frame.city.Pan()) ||
        !out.Mix(out.leaves, leaves, fade, frame.leaves.Pan()) ||
        !out.Mix(out.birds, 0.032f * frame.BirdGain(), fade, frame.birds.Pan())) {
        LogWrite(LogLevel::Warn, "XAudio2: voice update failed");
        output_.reset();
    }
}

} // namespace dsim
