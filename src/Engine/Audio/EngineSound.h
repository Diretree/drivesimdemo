#pragma once

#include <memory>

namespace dsim {

class EngineSound
{
public:
    EngineSound();
    ~EngineSound();
    void Init();
    void Update(float rpm, float speed, bool accelerating, bool raining, bool audible, float deltaTime);
    [[nodiscard]] bool Available() const { return output_ != nullptr; }

private:
    struct Output;
    std::unique_ptr<Output> output_;
};

} // namespace dsim
