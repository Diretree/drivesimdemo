#pragma once

#include <Engine/Assets/MeshFactory.h>
#include <algorithm>
#include <cmath>

namespace game {

// Два соседних здания по контурам OSM. У гимназии к бульвару
// выходит двухэтажное крыло, за ним — четыре этажа учебных классов.
inline constexpr uint64_t kGymnasium35 = 93603068;
inline constexpr uint64_t kMall15 = 412535275;
inline constexpr float kSchoolFront = 8.6f;
inline constexpr float kSchoolRear = 14.6f;
inline constexpr float kMallHeight = 8.2f;

// Целое число окон на стену, чтобы оконный проём не огибал угол здания.
inline int FacadeBays(float length)
{
    return (std::max)(1, static_cast<int>(std::round(length / 3.2f)));
}

// Кулибина: после скругления первый прямой метр от вершины поворота у
// Сбербанка соответствует 423,44 м от начала маршрута (экстраполяция оси).
inline constexpr float kBankStation = 423.44f;
inline constexpr float kCrossing = kBankStation + 247.7f; // пересечение дорожек OSM
// Границы парковок — оценка по панорамам и расстояниям до фасадов.
inline constexpr dsim::RoadAccess kAccesses[] = {
    {kBankStation + 23, kBankStation + 49, false, true},
    {kBankStation + 76, kBankStation + 83, false, false},
    {kBankStation + 76, kBankStation + 83, true, false},
    {kBankStation + 112, kBankStation + 135.4f, false, true},
    {kCrossing - 2, kCrossing + 2, false, false},
    {kCrossing - 2, kCrossing + 2, true, false},
    {kBankStation + 279, kBankStation + 287, false, false},
    {kBankStation + 292, kBankStation + 305, false, true}
};

} // namespace game
