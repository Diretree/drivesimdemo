#include "Log.h"

#include <cerrno>
#include <cstdio>
#include <mutex>

#include <windows.h>

namespace dsim {
namespace {

std::mutex g_logMutex;
std::FILE* g_logFile = nullptr;

const char* LevelToString(LogLevel level)
{
    switch (level) {
    case LogLevel::Trace: return "TRACE";
    case LogLevel::Info:  return "INFO ";
    case LogLevel::Warn:  return "WARN ";
    case LogLevel::Error: return "ERROR";
    }
    return "?????";
}

} // namespace

void LogInit(const std::string& filePath)
{
    std::lock_guard lock(g_logMutex);
    if (g_logFile == nullptr) {
        // "w" — затираем старый лог при каждом запуске, чтобы файл не рос бесконечно.
        // fopen_s — безопасный вариант MSVC (без предупреждения C4996).
        const errno_t result = fopen_s(&g_logFile, filePath.c_str(), "w");
        if (result != 0) {
            g_logFile = nullptr;
        }
    }
}

void LogShutdown()
{
    std::lock_guard lock(g_logMutex);
    if (g_logFile != nullptr) {
        std::fclose(g_logFile);
        g_logFile = nullptr;
    }
}

void LogWrite(LogLevel level, const std::string& message)
{
    // Формат строки: [LEVEL] сообщение
    const std::string line = std::string("[") + LevelToString(level) + "] " + message + "\n";

    std::lock_guard lock(g_logMutex);

    // 1. Консоль.
    std::fputs(line.c_str(), stdout);

    // 2. Отладчик (View -> Output в Visual Studio).
    OutputDebugStringA(line.c_str());

    // 3. Файл (если открыт). fflush — чтобы запись гарантированно попала на диск.
    if (g_logFile != nullptr) {
        std::fputs(line.c_str(), g_logFile);
        std::fflush(g_logFile);
    }
}

std::string ToUtf8(const std::wstring& text)
{
    if (text.empty()) {
        return {};
    }

    // Два прохода WideCharToMultiByte: сначала узнаём нужный размер,
    // потом пишем в буфер. Так делают все примеры MSDN.
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                         static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return {};
    }

    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        result.data(), size, nullptr, nullptr);
    return result;
}

} // namespace dsim