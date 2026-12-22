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

} // namespace dsim