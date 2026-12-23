#pragma once

// Минимальный логгер: пишет сообщение в три места одновременно:
//   1. stdout          — видно при запуске из терминала;
//   2. OutputDebugString — видно в отладчике Visual Studio и RenderDoc;
//   3. файл dsim.log   — сохраняется после закрытия приложения.
//
// Тредовая безопасность — через мьютекс. На M0 этого достаточно;
// усложнять логгер пока незачем.

#include <string>

namespace dsim {

enum class LogLevel
{
    Trace,
    Info,
    Warn,
    Error,
};

// Открывает файл лога. Вызывается один раз в main() до всего остального.
void LogInit(const std::string& filePath);

// Закрывает файл лога. Вызывать перед выходом из main().
void LogShutdown();

// Записывает сообщение. Все сообщения дублируются в консоль, отладчик и файл.
void LogWrite(LogLevel level, const std::string& message);

// Конвертация wide-строки (UTF-16 — «родная» строка Windows) в UTF-8.
// Нужна для логирования путей и имён: логгер пишет UTF-8, а Win32 API
// оперирует wchar_t. Пустая строка -> пустой результат.
std::string ToUtf8(const std::wstring& text);

} // namespace dsim