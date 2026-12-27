#pragma once

// Обёртка над Win32-окном: регистрация класса окна, создание окна,
// цикл сообщений (message pump) и базовые события (размер, закрытие).
// ESC с M12 — игровая клавиша меню, окно не закрывает.
//
// Это фундамент всего движка: все последующие этапы (DX11, ввод, рендер)
// будут привязаны к HWND этого окна.

#include <cstdint>
#include <functional>
#include <string>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace dsim {

struct WindowConfig
{
    std::wstring title = L"Driving Sim";
    uint32_t width = 1280;
    uint32_t height = 720;
};

class Window
{
public:
    // Регистрирует класс окна и создаёт окно. Возвращает false при ошибке.
    bool Init(const WindowConfig& config);

    // Уничтожает окно.
    void Shutdown();

    [[nodiscard]] HWND Handle() const { return hwnd_; }

    // true, если окно закрывается (крестик или Alt+F4).
    [[nodiscard]] bool ShouldClose() const { return shouldClose_; }

    // Обрабатывает все накопленные сообщения Windows (message pump).
    // Возвращает false, если пришло WM_QUIT — пора выходить из главного цикла.
    bool ProcessMessages();

    // Меняет заголовок окна (используется для счётчика FPS).
    void SetTitle(const std::wstring& title);

    // Возвращает true один раз, если окно меняло размер с прошлого вызова,
    // и записывает новый размер клиентской области.
    bool ConsumeResize(uint32_t& width, uint32_t& height);

    // --- Мышь (M2: управление камерами) ---

    // Накопленная дельта перемещения мыши в пикселях с прошлого вызова
    // (знак: +X вправо, +Y вниз — как в экранных координатах).
    // Возвращает false, если мышь не двигалась.
    bool ConsumeMouseDelta(float& deltaX, float& deltaY);

    // Щелчки колеса с прошлого вызова: +1 за щелчок «на себя», -1 «от себя».
    float ConsumeWheelDelta();

    // Левая кнопка мыши зажата (для «перетаскивания» — вращение камер).
    [[nodiscard]] bool IsMouseLeftDown() const { return mouseLeftDown_; }

    // --- Внешний обработчик сообщений (M7: Dear ImGui) ---

    // Обрабатывает сообщения окна ДО нашей логики. Возвращает true, если
    // сообщение полностью поглощено и дальше обрабатывать его не нужно.
    // Нужен, чтобы UI (ImGui) видел все события мыши и клавиатуры.
    using MessageHandler = std::function<bool(HWND, UINT, WPARAM, LPARAM)>;
    void SetMessageHandler(MessageHandler handler) { messageHandler_ = std::move(handler); }

    [[nodiscard]] uint32_t Width() const { return width_; }
    [[nodiscard]] uint32_t Height() const { return height_; }

private:
    // Статический «мост» из Win32 API в наш объект: Win32 вызывает обработчик
    // как обычную функцию, объекта она не видит — указатель на Window мы
    // храним в пользовательских данных окна (GWLP_USERDATA).
    static LRESULT CALLBACK WndProcThunk(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

    // Собственный обработчик сообщений этого окна.
    LRESULT WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND hwnd_ = nullptr;
    bool shouldClose_ = false;
    uint32_t width_ = 0;
    uint32_t height_ = 0;

    // Отложенное событие resize: WM_SIZE прилетает из message pump,
    // а обрабатывать его нужно в подходящий момент игрового цикла.
    bool resizePending_ = false;
    uint32_t pendingWidth_ = 0;
    uint32_t pendingHeight_ = 0;

    // Состояние мыши (накапливается в WndProc, потребляется игрой через
    // Consume*-методы — тот же паттерн «отложенного события», что и resize).
    bool mouseLeftDown_ = false;
    bool hasLastMousePos_ = false;
    int lastMouseX_ = 0;
    int lastMouseY_ = 0;
    float mouseDeltaX_ = 0.0f;
    float mouseDeltaY_ = 0.0f;
    float wheelNotches_ = 0.0f;

    // Внешний обработчик сообщений (ImGui); вызывается первым в WndProc.
    MessageHandler messageHandler_;
};

} // namespace dsim