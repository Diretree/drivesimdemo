#include "EngineSound.h"
#include "SoundFrame.h"

#include <Engine/Core/HrCheck.h>
#include <Engine/Core/Log.h>
#include <Engine/Graphics/ComPtr.h>

#include <xaudio2.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>
#include <random>

namespace dsim {
namespace {
constexpr int kSampleRate = 48000;
constexpr float kTau = 2 * std::numbers::pi_v<float>;
constexpr int kFade = kSampleRate / 50;
constexpr int kBlock = kSampleRate / 100;

struct Biquad
{
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1 = 0, z2 = 0;

    void LowPass(float hz)
    {
        const float k = std::tan(std::numbers::pi_v<float> * hz / kSampleRate);
        const float d = std::numbers::sqrt2_v<float> * k;
        const float norm = 1 / (1 + d + k*k);
        b0 = b2 = k*k * norm;
        b1 = 2 * b0;
        a1 = 2 * (k*k - 1) * norm;
        a2 = (1 - d + k*k) * norm;
    }

    void BandPass(float low, float high)
    {
        const float l = std::tan(std::numbers::pi_v<float> * low / kSampleRate);
        const float h = std::tan(std::numbers::pi_v<float> * high / kSampleRate);
        const float bandwidth = h - l;
        const float norm = 1 / (1 + bandwidth + l*h);
        b0 = bandwidth * norm;
        b1 = 0;
        b2 = -b0;
        a1 = 2 * (l*h - 1) * norm;
        a2 = (1 - bandwidth + l*h) * norm;
    }

    float Process(float x)
    {
        const float y = b0*x + z1;
        z1 = b1*x - a1*y + z2;
        z2 = b2*x - a2*y;
        return y;
    }
};

// Сглаживаем стык шумовых петель за 20 мс без провала громкости.
void BlendLoop(auto& data)
{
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

struct EngineSound::Output : IXAudio2VoiceCallback
{
    // Уничтожаем голос раньше буфера: XAudio2 читает исходные данные по ссылке.
    ComApartment apartment;
    ComPtr<IXAudio2> audio;
    std::unique_ptr<IXAudio2MasteringVoice, DestroyVoice> master;
    std::array<float, 4 * kSampleRate> windSamples {}, rainSamples {};
    std::array<float, 4 * kSampleRate> rollingSamples {}, spraySamples {}, groundSamples {};
    std::array<float, 7 * kSampleRate> leafSamples {};
    std::array<float, 11 * kSampleRate> citySamples {};
    std::array<float, 19 * kSampleRate> birdSamples {};
    // Игровой поток пишет в свободный слот, XAudio2 читает свой. Третий
    // слот хранит последний опубликованный кадр, без ожидания и блокировок.
    std::array<SoundFrame, 3> frames {};
    static constexpr int kReady = 4;
    std::atomic<int> pending {1};
    int writing = 0, reading = 2;
    std::atomic<bool> failed {false};
    std::array<std::array<float, 2 * kBlock>, 3> buffers {};
    IXAudio2SourceVoice* stream = nullptr; // неизменяемая ссылка для callback
    float rpm = 800, throttle = 0, motorPhase = 0, speed = 0, audible = 0;
    Biquad exhaust, asphalt;
    size_t cursor = 0;
    struct Gains
    {
        float motor = 0, rolling = 0, ground = 0, spray = 0, wind = 0, rain = 0;
        float city = 0, leaves = 0, birds = 0;
    };
    std::array<Gains, 2> gains {};
    // DestroyVoice дожидается завершения callback до освобождения данных.
    std::unique_ptr<IXAudio2SourceVoice, DestroyVoice> voice;

    void Submit(float* data)
    {
        XAUDIO2_BUFFER buffer {};
        buffer.AudioBytes = 2 * kBlock * sizeof(float);
        buffer.pAudioData = reinterpret_cast<const BYTE*>(data);
        buffer.pContext = data;
        if (FAILED(stream->SubmitSourceBuffer(&buffer))) failed = true;
    }

    void STDMETHODCALLTYPE OnBufferEnd(void* context) override
    {
        if (pending.load() & kReady) reading = pending.exchange(reading) & ~kReady;
        auto* data = static_cast<float*>(context);
        Render(data, frames[reading]);
        Submit(data);
    }
    void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) override { failed = true; }
    void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) override {}
    void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
    void STDMETHODCALLTYPE OnStreamEnd() override {}
    void STDMETHODCALLTYPE OnBufferStart(void*) override {}
    void STDMETHODCALLTYPE OnLoopEnd(void*) override {}

    void MakeAmbience()
    {
        std::minstd_rand random(20);
        std::uniform_real_distribution<float> noise(-1, 1);
        Biquad sand, water, stone;
        sand.BandPass(350, 850);
        water.BandPass(900, 2200);
        stone.LowPass(180);
        float brown = 0, drift = 0, decay = 0, stoneEnvelope = 0;
        for (size_t i = 0; i < rollingSamples.size(); ++i) {
            // Коричневый шум с утечкой и отсечением медленного дрейфа.
            brown = 0.99f * brown + 0.03f * noise(random);
            drift += 0.004f * (brown - drift);
            rollingSamples[i] = brown - drift;
            spraySamples[i] = water.Process(noise(random));
            const float t = float(i) / kSampleRate;
            const float texture = 0.75f + 0.14f * std::sin(27*t) + 0.09f * std::sin(61*t);
            // Случайное событие запускает огибающую, в сигнал импульс не попадает.
            decay = noise(random) > 0.9996f ? 1.f : decay * 0.9992f;
            stoneEnvelope += 0.004f * (decay - stoneEnvelope);
            groundSamples[i] = texture * sand.Process(noise(random))
                + 0.32f * stone.Process(stoneEnvelope * noise(random));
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

    float Motor(float targetRpm, float pedal)
    {
        constexpr float kResponse = 18.f / kSampleRate;
        rpm += kResponse * (targetRpm - rpm);
        throttle += kResponse * (pedal - throttle);
        const float f0 = (rpm / 60.f) * 2.f;
        // Четыре вспышки за цикл: сохраняем фазу и на стыках буферов.
        motorPhase += kTau * f0 / kSampleRate;
        if (motorPhase >= 4 * kTau) motorPhase -= 4 * kTau;
        const float pulse = 1 + 0.055f * std::sin(0.25f * motorPhase) + 0.025f * std::cos(0.5f * motorPhase);
        const float load = std::clamp((throttle - 0.05f) / 0.95f, 0.f, 1.f);
        const float revs = std::clamp((rpm - 900) / 5100, 0.f, 1.f);
        const float overrun = std::clamp((rpm - 1300) / 200, 0.f, 1.f)
            * (1 - std::clamp(load * 10, 0.f, 1.f));
        if (cursor % 32 == 0) exhaust.LowPass(350 + 1250 * load * revs);
        const float tone = 0.20f * std::sin(0.5f * motorPhase) + 0.34f * std::sin(motorPhase)
            + (0.13f - 0.09f * overrun) * std::sin(2 * motorPhase)
            + 0.21f * load * std::sin(3 * motorPhase);
        return exhaust.Process(std::tanh(tone * pulse * (1 + 0.35f * load)))
            * (0.09f + 0.095f * load - 0.025f * overrun);
    }

    void Render(float* data, const SoundFrame& frame)
    {
        const float pedal = frame.throttle < 0 ? float(frame.accelerating)
            : std::clamp(frame.throttle, 0.f, 1.f);
        const float targetRpm = std::clamp(frame.rpm, 0.f, 8000.f);
        const float targetSpeed = (std::min)(std::abs(frame.speed) / 30.f, 1.f);
        const float roll = frame.Rolling();
        std::array<Gains, 2> targets {};
        for (int c = 0; c < 2; ++c) {
            const float side = c == 0 ? -1.f : 1.f;
            auto& g = targets[c];
            g.motor = targetRpm > 0 ? frame.vehicle : 0;
            g.rolling = 0.16f * roll * frame.pavement;
            g.ground = 0.19f * roll * frame.ground;
            g.spray = 0.105f * frame.Spray();
            g.wind = 0.016f + 0.04f * frame.rain + 0.19f * targetSpeed * frame.vehicle;
            g.rain = 0.16f * frame.rain;
            g.city = frame.city.Gain() * (0.035f + 0.06f * frame.daylight) * std::sqrt(1 + side * frame.city.Pan());
            g.leaves = frame.leaves.Gain() * (0.04f + 0.07f * frame.gust) * std::sqrt(1 + side * frame.leaves.Pan());
            g.birds = 0.025f * frame.BirdGain() * std::sqrt(1 + side * frame.birds.Pan());
        }
        for (int i = 0; i < kBlock; ++i, ++cursor) {
            audible += (float(frame.audible) - audible) * (400.f / kSampleRate);
            speed += (targetSpeed - speed) * (18.f / kSampleRate);
            if (cursor % 32 == 0) asphalt.LowPass(220 + 160 * speed);
            const float motor = Motor(targetRpm, pedal);
            float rolling = 0, ground = 0, spray = 0;
            // Разные участки петли для четырёх колёс. Доли покрытий общие.
            constexpr size_t kLoop = 4 * kSampleRate - kFade;
            constexpr size_t kOffsets[] = {0, 39107, 91771, 150013};
            for (size_t offset : kOffsets) {
                const size_t j = kFade + (cursor + offset) % kLoop;
                rolling += rollingSamples[j];
                ground += groundSamples[j];
                spray += spraySamples[j];
            }
            rolling = asphalt.Process(0.5f * rolling);
            const auto loop = [this](const auto& samples) {
                return samples[kFade + cursor % (samples.size() - kFade)];
            };
            for (int c = 0; c < 2; ++c) {
                auto& g = gains[c];
                const auto& t = targets[c];
                const auto mix = [](float x, float& gain, float target, float rate) {
                    gain += (target - gain) * (rate / kSampleRate);
                    return x * gain;
                };
                const float sample = mix(motor, g.motor, t.motor, 18)
                    + mix(rolling, g.rolling, t.rolling, 18)
                    + mix(0.5f * ground, g.ground, t.ground, 18)
                    + mix(0.5f * spray, g.spray, t.spray, 18)
                    + mix(loop(windSamples), g.wind, t.wind, 4)
                    + mix(loop(rainSamples), g.rain, t.rain, 4)
                    + mix(loop(citySamples), g.city, t.city, 4)
                    + mix(loop(leafSamples), g.leaves, t.leaves, 4)
                    + mix(birdSamples[cursor % birdSamples.size()], g.birds, t.birds, 4);
                *data++ = std::clamp(std::tanh(sample * audible * 0.75f), -0.85f, 0.85f);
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
        BlendLoop(windSamples);
        BlendLoop(rainSamples);
        BlendLoop(rollingSamples);
        BlendLoop(spraySamples);
        BlendLoop(groundSamples);
        BlendLoop(citySamples);
        BlendLoop(leafSamples);

        const WAVEFORMATEX format {WAVE_FORMAT_IEEE_FLOAT, 2, kSampleRate,
                                   kSampleRate * 2 * sizeof(float), 2 * sizeof(float), 32, 0};
        DSIM_REQUIRE(audio->CreateSourceVoice(&stream, &format, 0, 1.f, this));
        voice.reset(stream);
        for (auto& buffer : buffers) Submit(buffer.data());
        DSIM_REQUIRE(voice->Start());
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
        LogWrite(LogLevel::Info, "XAudio2: stereo stream, motor, weather, tires, city, foliage and birds started");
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

void EngineSound::Update(const SoundFrame& frame, float)
{
    if (!output_) return;
    auto& out = *output_;
    if (out.failed) {
        LogWrite(LogLevel::Warn, "XAudio2: stereo stream failed");
        output_.reset();
        return;
    }
    out.frames[out.writing] = frame;
    out.writing = out.pending.exchange(out.writing | Output::kReady) & ~Output::kReady;
}

} // namespace dsim
