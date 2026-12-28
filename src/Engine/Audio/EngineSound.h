#pragma once

#include <memory>

namespace dsim {

struct SoundFrame;

class EngineSound
{
public:
    EngineSound();
    ~EngineSound();
    void Init();
    void Update(const SoundFrame& frame, float deltaTime);
    // Общая громкость всех голосов (0..1): один SetVolume на mastering voice.
    // Применяется сразу, если звук инициализирован; иначе — при следующем Init().
    void SetMasterVolume(float volume);
    [[nodiscard]] bool Available() const { return output_ != nullptr; }

private:
    struct Output;
    std::unique_ptr<Output> output_;
    float masterVolume_ = 1.0f;
};

} // namespace dsim
