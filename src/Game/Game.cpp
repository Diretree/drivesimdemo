#include "Game.h"

#include <Engine/Core/Log.h>

#include <format>

namespace game {

bool Game::OnInit()
{
    dsim::LogWrite(dsim::LogLevel::Info,
                   "Game initialized (M0: window + FPS counter + GDI clear)");

    // Тёмно-синяя закраска вместо белого «мигания» при первой отрисовке.
    // Кисть создаётся один раз — в кадре аллокаций быть не должно.
    clearColorBrush_ = CreateSolidBrush(RGB(16, 20, 28));
    return clearColorBrush_ != nullptr;
}

void Game::OnUpdate(float deltaTime)
{
    // Подсчёт FPS: копим время и кадры, заголовок обновляем раз в 0.5 секунды.
    fpsTimer_ += deltaTime;
    ++frameCounter_;

    if (fpsTimer_ >= 0.5f) {
        const double fps = static_cast<double>(frameCounter_) / fpsTimer_;

        MainWindow().SetTitle(std::format(L"Driving Sim | {:.1f} FPS", fps));

        fpsTimer_ = 0.0f;
        frameCounter_ = 0;
    }
}

void Game::OnRender()
{
    // Временная GDI-закраска окна: до M1 (DX11) другого способа «нарисовать кадр» нет.
    // В M1 этот метод полностью заменит вызов рендер-пайплайна.
    const HWND hWnd = MainWindow().Handle();

    HDC deviceContext = GetDC(hWnd);
    if (deviceContext != nullptr) {
        RECT clientRect {};
        GetClientRect(hWnd, &clientRect);

        FillRect(deviceContext, &clientRect, clearColorBrush_);

        ReleaseDC(hWnd, deviceContext);
    }
}

void Game::OnShutdown()
{
    if (clearColorBrush_ != nullptr) {
        DeleteObject(clearColorBrush_);
        clearColorBrush_ = nullptr;
    }

    dsim::LogWrite(dsim::LogLevel::Info, "Game shutdown");
}

} // namespace game