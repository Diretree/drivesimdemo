#include "Settings.h"

// VK_*-коды клавиш — из Win32. Заголовок лёгкий (см. Settings.h), windows.h
// тянем только здесь.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <format>
#include <fstream>

namespace game {
namespace {

// Убирает пробелы и \r по краям строки (файл могут править в Блокноте).
std::string Trim(const std::string& line)
{
    const auto space = [](char ch) { return ch == ' ' || ch == '\t' || ch == '\r'; };
    size_t begin = 0;
    while (begin < line.size() && space(line[begin])) ++begin;
    size_t end = line.size();
    while (end > begin && space(line[end - 1])) --end;
    return line.substr(begin, end - begin);
}

} // namespace

CarBindings DefaultCarBindings()
{
    // По умолчанию управление стрелками (M12): вверх — газ, вниз — тормоз
    // и задний ход, влево/вправо — руль. Ручник — Пробел, сброс — R.
    return { VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_SPACE, 'R' };
}

int& CarActionKey(CarBindings& bindings, CarAction action)
{
    switch (action) {
    case kAccelerate: return bindings.accelerate;
    case kBrake: return bindings.brake;
    case kSteerLeft: return bindings.steerLeft;
    case kSteerRight: return bindings.steerRight;
    case kHandbrake: return bindings.handbrake;
    case kReset: return bindings.reset;
    }
    return bindings.accelerate; // недостижимо: kActionCount закрывает список
}

const char* CarActionName(CarAction action)
{
    switch (action) {
    case kAccelerate: return "Газ / вперёд";
    case kBrake: return "Тормоз / задний ход";
    case kSteerLeft: return "Поворот влево";
    case kSteerRight: return "Поворот вправо";
    case kHandbrake: return "Ручной тормоз";
    case kReset: return "Сброс машины";
    }
    return "";
}

std::string KeyName(int virtualKey)
{
    if (virtualKey == 0) return "не назначено";
    switch (virtualKey) {
    case VK_UP: return "↑";
    case VK_DOWN: return "↓";
    case VK_LEFT: return "←";
    case VK_RIGHT: return "→";
    case VK_SPACE: return "Пробел";
    case VK_RETURN: return "Enter";
    case VK_BACK: return "Backspace";
    case VK_TAB: return "Tab";
    case VK_ESCAPE: return "Esc";
    case VK_CONTROL: return "Ctrl";
    case VK_SHIFT: return "Shift";
    case VK_MENU: return "Alt";
    case VK_DELETE: return "Del";
    case VK_INSERT: return "Ins";
    case VK_HOME: return "Home";
    case VK_END: return "End";
    case VK_PRIOR: return "PageUp";
    case VK_NEXT: return "PageDown";
    }
    if (virtualKey >= 'A' && virtualKey <= 'Z') return std::string(1, static_cast<char>(virtualKey));
    if (virtualKey >= '0' && virtualKey <= '9') return std::string(1, static_cast<char>(virtualKey));
    if (virtualKey >= VK_F1 && virtualKey <= VK_F24) {
        return std::format("F{}", virtualKey - VK_F1 + 1);
    }
    return std::format("0x{:02X}", virtualKey);
}

bool LoadGameSettings(const std::wstring& path, GameSettings& settings)
{
    std::ifstream file(path);
    if (!file) return false; // нет файла — остаются значения по умолчанию
    settings = GameSettings{};
    std::string line;
    while (std::getline(file, line)) {
        const size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = Trim(line.substr(0, equals));
        const std::string value = Trim(line.substr(equals + 1));
        if (key == "MasterVolume") {
            settings.masterVolume = std::clamp(static_cast<float>(std::atof(value.c_str())), 0.f, 1.f);
        } else if (key == "Muted") {
            settings.muted = value == "1";
        } else if (key == "KeyAccelerate") {
            settings.car.accelerate = std::atoi(value.c_str());
        } else if (key == "KeyBrake") {
            settings.car.brake = std::atoi(value.c_str());
        } else if (key == "KeySteerLeft") {
            settings.car.steerLeft = std::atoi(value.c_str());
        } else if (key == "KeySteerRight") {
            settings.car.steerRight = std::atoi(value.c_str());
        } else if (key == "KeyHandbrake") {
            settings.car.handbrake = std::atoi(value.c_str());
        } else if (key == "KeyReset") {
            settings.car.reset = std::atoi(value.c_str());
        }
    }
    return true;
}

bool SaveGameSettings(const std::wstring& path, const GameSettings& settings)
{
    std::ofstream file(path);
    if (!file) return false;
    file << "; Настройки Driving Sim (M12). Формат: ключ=значение.\n"
         << "MasterVolume=" << std::format("{:.2f}", settings.masterVolume) << "\n"
         << "Muted=" << (settings.muted ? 1 : 0) << "\n"
         << "KeyAccelerate=" << settings.car.accelerate << "\n"
         << "KeyBrake=" << settings.car.brake << "\n"
         << "KeySteerLeft=" << settings.car.steerLeft << "\n"
         << "KeySteerRight=" << settings.car.steerRight << "\n"
         << "KeyHandbrake=" << settings.car.handbrake << "\n"
         << "KeyReset=" << settings.car.reset << "\n";
    return static_cast<bool>(file);
}

} // namespace game
