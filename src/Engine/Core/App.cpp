#include "App.h"

#include "Log.h"

namespace dsim {

int App::Run(const WindowConfig& config)
{
    // 1. Окно.
    if (!window_.Init(config)) {
        LogWrite(LogLevel::Error, "Window initialization failed");
        return 1;
    }

    // 2. Таймер кадра.
    time_.Init();

    // 3. Инициализация приложения (исключения из загрузки ресурсов — сюда).
    if (!OnInit()) {
        LogWrite(LogLevel::Error, "App initialization failed");
        window_.Shutdown();
        return 1;
    }

    LogWrite(LogLevel::Info, "Main loop started");

    // 4. Главный цикл: пока окно открыто — обрабатываем сообщения,
    //    обновляем симуляцию и рисуем кадр.
    while (window_.ProcessMessages()) {
        // Resize окна → уведомляем приложение (пересоздание swap chain и т.п.).
        uint32_t resizeWidth = 0;
        uint32_t resizeHeight = 0;
        if (window_.ConsumeResize(resizeWidth, resizeHeight)) {
            OnResize(resizeWidth, resizeHeight);
        }

        const float deltaTime = static_cast<float>(time_.Tick());

        OnUpdate(deltaTime);
        OnRender();
    }

    LogWrite(LogLevel::Info, "Main loop finished");

    // 5. Завершение.
    OnShutdown();
    window_.Shutdown();
    return 0;
}

void App::OnResize(uint32_t /*width*/, uint32_t /*height*/)
{
    // По умолчанию — ничего не делаем. Производные классы переопределяют.
}

} // namespace dsim