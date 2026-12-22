#include "Time.h"

#include <windows.h>

namespace dsim {

void Time::Init()
{
    // Спрашиваем у системы частоту счётчика: сколько тиков в секунду.
    LARGE_INTEGER frequency {};
    QueryPerformanceFrequency(&frequency);
    frequency_ = frequency.QuadPart;

    startCounts_ = ReadCounts();
    lastCounts_ = startCounts_;
}

double Time::Tick()
{
    const int64_t now = ReadCounts();

    // Дельта в тиках, пересчитанная в секунды.
    const double deltaSeconds =
        static_cast<double>(now - lastCounts_) / static_cast<double>(frequency_);

    lastCounts_ = now;
    return deltaSeconds;
}

double Time::TimeSinceStart() const
{
    const int64_t now = ReadCounts();
    return static_cast<double>(now - startCounts_) / static_cast<double>(frequency_);
}

int64_t Time::ReadCounts() const
{
    LARGE_INTEGER counts {};
    QueryPerformanceCounter(&counts);
    return counts.QuadPart;
}

} // namespace dsim