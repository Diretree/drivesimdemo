#pragma once

// Таймер кадра на основе QueryPerformanceCounter.
//
// Почему не GetTickCount? Он тикает с точностью ~15 мс — для delta time
// этого мало. QueryPerformanceCounter даёт высокоточный монотонный счётчик
// (обычно наносекундное разрешение) — стандартный способ измерения времени
// в игровых движках.

#include <cstdint>

namespace dsim {

class Time
{
public:
    // Сбрасывает отсчёт. Вызывать один раз перед первым Tick().
    void Init();

    // Возвращает время (в секундах), прошедшее с предыдущего вызова,
    // и сдвигает «текущую точку» на сейчас.
    double Tick();

    // Время (в секундах) с момента Init().
    double TimeSinceStart() const;

private:
    // Текущие показания счётчика (в тиках).
    int64_t ReadCounts() const;

    int64_t frequency_ = 0;    // тиков счётчика в секунду
    int64_t startCounts_ = 0;  // показания счётчика в момент Init()
    int64_t lastCounts_ = 0;   // показания счётчика в момент последнего Tick()
};

} // namespace dsim