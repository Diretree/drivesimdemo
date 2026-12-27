#pragma once

// Пользовательские настройки (M12): громкость звука и привязки клавиш
// автомобиля. Хранятся в текстовом файле key=value (settings.ini рядом с exe):
// без зависимостей, читается и правится вручную. Загрузку и сохранение
// реализует Settings.cpp; экземпляр хранит game::Game (settings_).

#include <string>

namespace game {

// Привязки клавиш автомобиля: virtual-key коды Win32 (VK_*), 0 — не
// назначено. Значения по умолчанию задаёт DefaultCarBindings() ниже.
struct CarBindings
{
    int accelerate = 0; // газ; стоя в R — возвращает передачу D
    int brake = 0;      // тормоз; почти на остановке включает R и задний ход
    int steerLeft = 0;
    int steerRight = 0;
    int handbrake = 0;
    int reset = 0;      // сброс машины на стартовую точку
};

// Значения по умолчанию (M12): стрелки + Пробел (ручник) + R (сброс).
CarBindings DefaultCarBindings();

// Настраиваемые действия: единый порядок для UI настроек и перехвата клавиш.
enum CarAction { kAccelerate, kBrake, kSteerLeft, kSteerRight, kHandbrake, kReset, kActionCount };

// Указатель на поле привязки действия и читаемое имя действия (UTF-8).
int& CarActionKey(CarBindings& bindings, CarAction action);
const char* CarActionName(CarAction action);

// Читаемое имя клавиши для меню (UTF-8): стрелки, буквы, цифры, F1–F24.
std::string KeyName(int virtualKey);

struct GameSettings
{
    float masterVolume = 1.0f; // общая громкость (0..1), mastering voice XAudio2
    bool muted = false;        // полностью без звука (клавиша M)
    CarBindings car = DefaultCarBindings();
};

// Загрузка/сохранение в текстовый файл key=value. Отсутствующий или нечитаемый
// файл — не ошибка: остаются значения по умолчанию (возвращается false).
bool LoadGameSettings(const std::wstring& path, GameSettings& settings);
bool SaveGameSettings(const std::wstring& path, const GameSettings& settings);

} // namespace game
