// Точка входа приложения.
//
// На M0–M1 приложение консольное (подсистема Console): при запуске из
// терминала виден лог. Позже, когда лог станет не нужен «в лоб», можно
// переключиться на оконную подсистему (WIN32 в add_executable + WinMain).

#include <Engine/Core/CrashHandler.h>
#include <Engine/Core/Log.h>

#include <Game/Game.h>

#include <exception>
#include <string>

int main()
{
    // Ранний crash handler: любой необработанный сбой попадёт в dsim.crash.log
    // со стеком вызовов (см. Engine/Core/CrashHandler).
    dsim::InstallCrashHandler();

    dsim::LogInit("dsim.log");
    dsim::LogWrite(dsim::LogLevel::Info, "DrivingSim starting...");

    int exitCode = 1;
    try {
        game::Game game;
        exitCode = game.Run();
    } catch (const std::exception& e) {
        // Исключения из инициализации (DSIM_REQUIRE, загрузка ассетов)
        // ловим здесь: логируем и корректно завершаемся.
        dsim::LogWrite(dsim::LogLevel::Error,
                       std::string("Fatal error: ") + e.what());
        exitCode = 1;
    }

    dsim::LogShutdown();
    return exitCode;
}