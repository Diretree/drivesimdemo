// Точка входа приложения.
//
// На M0 приложение консольное (подсистема Console): при запуске из терминала
// виден лог. Позже, когда лог станет не нужен «в лоб», можно переключиться
// на оконную подсистему (WIN32 в add_executable + точка входа WinMain).

#include <Engine/Core/Log.h>

#include <Game/Game.h>

int main()
{
    dsim::LogInit("dsim.log");
    dsim::LogWrite(dsim::LogLevel::Info, "DrivingSim starting...");

    game::Game game;
    const int exitCode = game.Run();

    dsim::LogShutdown();
    return exitCode;
}