#include "Game.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace game {

void Game::DrawDrivingHud()
{
    using namespace DirectX;
    const auto pose = simulation_->GetPose();
    const auto display = ImGui::GetIO().DisplaySize;
    // Размеры в условных пикселях для окна 1280×720. Общий масштаб
    // сохраняет круглую форму тахометра при любых пропорциях окна.
    const float scale = std::clamp((std::min)(display.x / 900, display.y / 720), 0.55f, 2.f);
    const float width = display.x / scale, height = display.y / scale;
    auto* draw = ImGui::GetBackgroundDrawList();
    const auto point = [scale](float x, float y) { return ImVec2(x * scale, y * scale); };
    const auto text = [&](float x, float y, float size, ImU32 color, const char* str) {
        auto* font = ImGui::GetFont();
        const auto bounds = font->CalcTextSizeA(size * scale, FLT_MAX, 0, str);
        draw->AddText(font, size * scale, {x * scale - bounds.x / 2, y * scale - bounds.y / 2},
                      color, str);
    };
    constexpr ImU32 kPanel = IM_COL32(8, 21, 31, 222);
    constexpr ImU32 kWhite = IM_COL32(247, 252, 255, 255);
    constexpr ImU32 kMuted = IM_COL32(182, 203, 214, 255);
    constexpr ImU32 kMint = IM_COL32(87, 238, 203, 255);
    constexpr ImU32 kRed = IM_COL32(255, 103, 91, 255);
    constexpr ImU32 kEdge = IM_COL32(164, 208, 221, 100);
    const float cx = width - 113, cy = height - 113;
    const auto center = point(cx, cy);
    draw->AddCircleFilled(center, 91 * scale, kPanel);
    draw->AddCircle(center, 91 * scale, kEdge);

    // Дуга на 7000 об/мин, последние 1000 выделены красным.
    const auto angle = [](float rpm) { return XM_PI * (0.78f + 1.44f * rpm / 7000); };
    const auto arc = [&](float from, float to, ImU32 color) {
        if (to <= from) return;
        draw->PathArcTo(center, 78 * scale, angle(from), angle(to));
        draw->PathStroke(color, 5 * scale);
    };
    arc(0, 6000, IM_COL32(78, 100, 114, 255));
    arc(6000, 7000, kRed);
    arc(0, (std::min)(pose.rpm, 6000.f), kMint);
    for (int i = 0; i <= 7; ++i) {
        const float a = angle(i * 1000.f);
        const char label[] = {static_cast<char>('0' + i), 0};
        text(cx + 64 * std::cos(a), cy + 64 * std::sin(a), 13, i < 6 ? kMuted : kRed, label);
    }
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.0f", std::abs(pose.speed) * 3.6f);
    text(cx, cy - 11, 55, kWhite, buffer);
    text(cx, cy + 20, 15, kMuted, "km/h");
    constexpr const char* kGears[] = {"R", "N", "D1", "D2", "D3", "D4", "D5"};
    draw->AddRectFilled(point(cx - 22, cy + 37), point(cx + 22, cy + 65),
                        pose.gear < 0 ? kRed : kMint, 7 * scale);
    text(cx, cy + 51, 22, IM_COL32(9, 29, 39, 255), kGears[pose.gear + 1]);
    text(cx, cy - 41, 12, handbrake_ ? kRed : kMuted, handbrake_ ? "BRAKE" : "RPM x1000");

    if (width < 490 || height < 250) return;
    // Север сверху. Мировой +Z направлен на север, экранный +Y вниз.
    // Левый прибор показывает 320 м по горизонтали.
    const float bottom = height - 22;
    draw->AddRectFilled(point(22, bottom - 172), point(246, bottom), kPanel, 14 * scale);
    draw->AddRect(point(22, bottom - 172), point(246, bottom), kEdge, 14 * scale);
    const int minutes = static_cast<int>(clock_.TimeOfDay() * 60) % 1440;
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d", minutes / 60, minutes % 60);
    text(58, bottom - 154, 19, clock_.running ? kWhite : kMint, buffer);
    text(175, bottom - 154, 14, kMuted, "Tolyatti");
    const float x = XMVectorGetX(pose.body.r[3]), z = XMVectorGetZ(pose.body.r[3]);
    const float mapY = bottom - 77;
    const auto project = [&](const XMFLOAT2& p) {
        return point(134 + (p.x - x) * 0.7f, mapY - (p.y - z) * 0.7f);
    };
    draw->PushClipRect(point(22, bottom - 136), point(246, bottom - 26), true);
    draw->AddRectFilled(point(22, bottom - 136), point(246, bottom - 26), IM_COL32(31, 58, 64, 225));
    for (const auto& path : mapPaths_) {
        for (size_t i = 1; i < path.size(); ++i) {
            draw->AddLine(project(path[i - 1]), project(path[i]), IM_COL32(76, 105, 109, 255), scale);
        }
    }
    for (const auto& road : streets_) {
        for (size_t i = 1; i < road.points.size(); ++i) {
            const auto a = road.points[i-1], b = road.points[i];
            if ((a.x-x > 175 && b.x-x > 175) || (x-a.x > 175 && x-b.x > 175) ||
                (a.y-z > 95 && b.y-z > 95) || (z-a.y > 95 && z-b.y > 95)) continue;
            draw->AddLine(project(a), project(b), road.lanes ? kMuted : IM_COL32(121, 152, 162, 255),
                          road.width * 0.7f * scale);
        }
    }
    for (const auto& p : boundary_) draw->PathLineTo(project(p));
    if (!boundary_.empty()) draw->PathStroke(kRed, 2 * scale, ImDrawFlags_Closed);
    for (const auto& [ring, bounds] : mapBuildings_) {
        // Отсекаем невидимые дома до триангуляции в ImGui. От стрелки
        // до границ карты 112 пикселей по ширине, до 59 по высоте.
        if (std::abs(bounds.Center.x - x) > bounds.Extents.x + 112 / 0.7f ||
            std::abs(bounds.Center.z - z) > bounds.Extents.z + 59 / 0.7f) continue;
        for (const auto& p : ring) draw->PathLineTo(project(p));
        draw->PathFillConcave(IM_COL32(96, 123, 134, 255));
    }
    for (const auto& p : route_) draw->PathLineTo(project(p));
    draw->PathStroke(kMint, 5 * scale);
    const float yaw = std::atan2(XMVectorGetX(pose.body.r[2]), XMVectorGetZ(pose.body.r[2]));
    const auto arrow = [&](float angle, float radius) {
        return point(134 + radius * std::sin(angle), mapY - radius * std::cos(angle));
    };
    draw->AddCircleFilled(point(134, mapY), 14 * scale, kPanel);
    draw->AddTriangleFilled(arrow(yaw, 11), arrow(yaw - 2.4f, 10), arrow(yaw + 2.4f, 10), kWhite);
    draw->PopClipRect();
    text(134, bottom - 13, 13, kMuted, cityCopyright_.c_str());
    if (!showRenderSettings_) {
        draw->AddRectFilled(point(22, 22), point(162, 52), kPanel, 8 * scale);
        text(92, 37, 15, kMuted, "TAB   Settings");
        if (weather_.wetness > 0 && height > 360) {
            draw->AddRectFilled(point(22, 58), point(162, 88), kPanel, 8 * scale);
            std::snprintf(buffer, sizeof(buffer), "Road wet  %.0f%%", std::ceil(100 * weather_.wetness));
            text(92, 73, 15, kWhite, buffer);
        }
    }
}

} // namespace game
