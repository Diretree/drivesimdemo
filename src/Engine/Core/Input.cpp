#include "Input.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace dsim {

void Input::Update()
{
    // Сдвигаем состояние текущего кадра в «прошлое» и читаем новое.
    // 256 итераций дёшевой Win32-функции — пренебрежимо мало для кадра.
    for (int i = 0; i < 256; ++i) {
        previousKeys_[i] = currentKeys_[i];

        // Бит 0x8000 — «клавиша зажата сейчас» (независимо от числа
        // нажатий с прошлого вызова GetAsyncKeyState).
        currentKeys_[i] = (GetAsyncKeyState(i) & 0x8000) != 0;
    }
}

bool Input::IsKeyDown(int virtualKey) const
{
    return currentKeys_[static_cast<unsigned char>(virtualKey)];
}

bool Input::IsKeyJustPressed(int virtualKey) const
{
    const unsigned char key = static_cast<unsigned char>(virtualKey);
    return currentKeys_[key] && !previousKeys_[key];
}

} // namespace dsim