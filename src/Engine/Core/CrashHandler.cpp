#include "CrashHandler.h"

#include <windows.h>
#include <dbghelp.h>

#include <cstdio>
#include <cstdarg>
#include <string>

#pragma comment(lib, "dbghelp.lib")

namespace dsim {
namespace {

// Пишет строку в файл через WriteFile — БЕЗ буферизации CRT.
// Важно: отчёт должен попасть на диск, даже если процесс умрёт прямо
// внутри обработчика (в т.ч. рекурсивным сбоем).
void WriteRaw(HANDLE file, const std::string& text)
{
    DWORD written = 0;
    WriteFile(file, text.c_str(), static_cast<DWORD>(text.size()), &written, nullptr);
}

std::string Format(const char* format, ...)
{
    char buffer[640];
    va_list args;
    va_start(args, format);
    _vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, format, args);
    va_end(args);
    return buffer;
}

std::string CurrentTimeString()
{
    SYSTEMTIME localTime {};
    GetLocalTime(&localTime);
    return Format("%04u-%02u-%02u %02u:%02u:%02u", localTime.wYear, localTime.wMonth,
                  localTime.wDay, localTime.wHour, localTime.wMinute, localTime.wSecond);
}

// Имя модуля, в котором находится адрес (для диагностики «какой DLL упал»).
std::string ModuleNameOfAddress(LPCVOID address)
{
    HMODULE module = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(address), &module) != 0 &&
        module != nullptr) {
        char moduleName[MAX_PATH] = {};
        GetModuleFileNameA(module, moduleName, MAX_PATH);
        return moduleName;
    }
    return "<unknown>";
}

// Папка с exe — единственный источник символов (наши .pdb рядом с exe).
// Символьный сервер Microsoft НЕ используем: он требует сеть и может
// подвесить обработчик намертво, если сети нет.
std::string ExeDirectoryA()
{
    char path[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    std::string fullPath(path);
    const size_t slash = fullPath.find_last_of("\\/");
    if (slash != std::string::npos) {
        fullPath.resize(slash); // без завершающего слэша — так dbghelp любит
    }
    return fullPath;
}

LONG WINAPI UnhandledExceptionFilter(EXCEPTION_POINTERS* info)
{
    // CreateFileW без буферизации: каждый WriteRaw сразу на диске.
    HANDLE file = CreateFileW(L"dsim.crash.log", GENERIC_WRITE, /*shareMode=*/0,
                              /*security=*/nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, /*templateFile=*/nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return EXCEPTION_EXECUTE_HANDLER;
    }

    const EXCEPTION_RECORD* record = info->ExceptionRecord;

    WriteRaw(file, "=== DSIM CRASH REPORT ===\n");
    WriteRaw(file, Format("Time           : %s\n", CurrentTimeString().c_str()));
    WriteRaw(file, Format("Exception code : 0x%08X\n", record->ExceptionCode));
    WriteRaw(file, Format("Exception flags: 0x%08X\n", record->ExceptionFlags));
    WriteRaw(file, Format("Fault address  : 0x%016llX\n",
                          reinterpret_cast<unsigned long long>(
                              reinterpret_cast<uintptr_t>(record->ExceptionAddress))));
    WriteRaw(file, Format("Fault module   : %s\n",
                          ModuleNameOfAddress(record->ExceptionAddress).c_str()));

    // Параметры исключения. Для ACCESS_VIOLATION: [0] — тип доступа
    // (0=чтение, 1=запись, 8= DEP), [1] — адрес по этому адресу.
    if (record->NumberParameters >= 2) {
        WriteRaw(file, Format(
            "Exception info : accessType=%llu address=0x%016llX\n",
            record->ExceptionInformation[0],
            static_cast<unsigned long long>(record->ExceptionInformation[1])));
    }

    WriteRaw(file, "\n--- Stack trace ---\n");

    // Символы: ищем .pdb только рядом с exe (см. ExeDirectoryA).
    // fInvadeProcess=FALSE — не загружать символы всех модулей сразу (быстрее).
    SymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME | SYMOPT_LOAD_ANYTHING);
    const std::string symbolPath = ExeDirectoryA();
    SymInitialize(GetCurrentProcess(), symbolPath.c_str(), /*fInvadeProcess=*/FALSE);

    // Стек вызовов в момент сбоя. CaptureStackBackTrace даёт адреса возврата;
    // вычитаем размер указателя — так получаем адрес вызывающего инструкции.
    void* stack[64] = {};
    const USHORT frameCount = CaptureStackBackTrace(/*SkipFrames=*/0, 64, stack, nullptr);

    // Буфер под SYMBOL_INFO + имя функции.
    alignas(void*) char symbolStorage[sizeof(SYMBOL_INFO) + 512] = {};
    SYMBOL_INFO* symbol = reinterpret_cast<SYMBOL_INFO*>(symbolStorage);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = 511;

    for (USHORT i = 0; i < frameCount; ++i) {
        const DWORD64 address =
            reinterpret_cast<DWORD64>(stack[i]) - sizeof(void*);

        DWORD64 displacement = 0;
        symbol->Name[0] = '\0';
        if (SymFromAddr(GetCurrentProcess(), address, &displacement, symbol) != 0) {
            WriteRaw(file, Format("#%02u  %s+0x%llX\n", i, symbol->Name,
                                  static_cast<unsigned long long>(displacement)));
        } else {
            WriteRaw(file, Format("#%02u  0x%016llX (no symbol)\n", i,
                                  static_cast<unsigned long long>(address)));
        }
    }

    SymCleanup(GetCurrentProcess());

    WriteRaw(file, "\n=== End of report ===\n");
    CloseHandle(file);

    // Отчёт записан — пусть система завершит процесс как обычно.
    return EXCEPTION_EXECUTE_HANDLER;
}

} // namespace

void InstallCrashHandler()
{
    SetUnhandledExceptionFilter(&UnhandledExceptionFilter);
}

} // namespace dsim