#pragma once

// Конкретное приложение симулятора.
// На M0 — окно, счётчик FPS в заголовке и GDI-закраска окна.
// С M1 (DX11) здесь появится рендер-пайплайн, с M9 — машина и физика.

#include <Engine/Core/App.h>

namespace game {

class Game : public dsim::App
{
protected:
    bool OnInit() override;
    void OnUpdate(float deltaTime) override;
    void OnRender() override;
    void OnShutdown() override;

private:
    // Кисть для GDI-закраски: создаётся ОДИН раз в OnInit, удаляется в OnShutdown.
    // Ресурсы в кадре не аллоцируем — см. правила в AGENTS.md.
    HBRUSH clearColorBrush_ = nullptr;

    // Накопители для подсчёта FPS: заголовок обновляем не каждый кадр,
    // а каждые 0.5 секунды — дёргать заголовок каждый кадр незачем.
    float fpsTimer_ = 0.0f;
    uint32_t frameCounter_ = 0;
};

} // namespace game