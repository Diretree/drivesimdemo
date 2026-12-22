#pragma once

// Базовый класс приложения: владеет окном и таймером кадра, запускает главный цикл.
// Производные классы (например, game::Game) реализуют виртуальные методы
// OnInit/OnUpdate/OnRender — классический паттерн «шаблонный метод»
// (Template Method): базовый класс задаёт скелет цикла, производный — содержание.

#include "Time.h"
#include "Window.h"

namespace dsim {

class App
{
public:
    App() = default;
    virtual ~App() = default;

    // Запускает главный цикл до закрытия окна. Возвращает код выхода из main().
    int Run(const WindowConfig& config = {});

protected:
    // Инициализация приложения (ресурсы, устройства). false — аварийное завершение.
    virtual bool OnInit() = 0;

    // Логика кадра: физика, ввод, игровая логика.
    // deltaTime — время в секундах с предыдущего кадра.
    virtual void OnUpdate(float deltaTime) = 0;

    // Отрисовка кадра. С M1 здесь будет вызов DX11-рендерера.
    virtual void OnRender() = 0;

    // Окно изменило размер (перетаскивание за рамку, maximize).
    // Здесь пересоздаются swap chain и viewport.
    virtual void OnResize(uint32_t width, uint32_t height);

    // Освобождение ресурсов после выхода из цикла.
    virtual void OnShutdown() {}

    // Доступ к окну для производных классов (заголовок, размер, HWND).
    [[nodiscard]] Window& MainWindow() { return window_; }

private:
    Window window_;
    Time time_;
};

} // namespace dsim