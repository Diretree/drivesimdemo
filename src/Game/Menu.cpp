#include "Game.h"

#include <imgui.h>

// Меню по ESC (M12). Здесь три части:
//   HandleMenu      — ввод меню: открытие/закрытие, перехват клавиши при
//                     переназначении, отбрасывание мыши и звук на паузе;
//   DrawMenu        — окна ImGui: главное меню и «Настройки»;
//   SaveUserSettings— запись settings.ini рядом с exe.
//
// Пока меню открыто, мир на паузе: OnUpdate не вызывает HandleCameraInput
// и UpdateCar, физика PhysX не шагает (см. Game.cpp).

namespace game {

void Game::SaveUserSettings() const
{
    SaveGameSettings(ExeDirectory() + L"settings.ini", settings_);
}

void Game::HandleMenu(float deltaTime)
{
    // WantCaptureKeyboard учитываем, чтобы ESC не срабатывал, пока ImGui
    // занял клавиатуру (например, тянется слайдер отладочной панели).
    ImGuiIO& io = ImGui::GetIO();
    const bool esc = input_.IsKeyJustPressed(VK_ESCAPE);
    const bool keyboardFree = !io.WantCaptureKeyboard;

    if (menuOpen_) {
        if (rebinding_ >= 0) {
            if (esc && keyboardFree) {
                rebinding_ = -1; // ESC отменяет переназначение, меню остаётся
            } else {
                // Перехват клавиши: Input хранит состояние всех 256 VK-кодов
                // с фронт-детекцией — достаточно одного прохода по диапазону.
                for (int vk = 0; vk < 256; ++vk) {
                    // Кнопки мыши (VK_LBUTTON..VK_XBUTTON2) не назначаем.
                    if (vk == VK_ESCAPE || (vk >= VK_LBUTTON && vk <= VK_XBUTTON2)) continue;
                    if (!input_.IsKeyJustPressed(vk)) continue;
                    // Если клавишу уже занято другим действием — освобождаем его,
                    // иначе одна клавиша управляла бы двумя командами.
                    for (int action = 0; action < kActionCount; ++action) {
                        int& key = CarActionKey(settings_.car, static_cast<CarAction>(action));
                        if (action != rebinding_ && key == vk) key = 0;
                    }
                    CarActionKey(settings_.car, static_cast<CarAction>(rebinding_)) = vk;
                    rebinding_ = -1;
                    SaveUserSettings();
                    break;
                }
            }
        } else if (esc && keyboardFree) {
            menuOpen_ = false;
        }
    } else if (esc && keyboardFree && GetForegroundWindow() == MainWindow().Handle()) {
        menuOpen_ = true;
    }

    if (!menuOpen_) {
        // Меню закрыли крестиком или ESC — сбрасываем вложенное состояние,
        // иначе следующее открытие сразу покажет старые окна.
        settingsOpen_ = false;
        rebinding_ = -1;
        return;
    }

    // Дельты мыши копятся в Window::WndProc, даже пока открыто меню. Отбрасываем
    // их, чтобы после закрытия камера не «дёрнулась» накопленным движением.
    float deltaX = 0.0f;
    float deltaY = 0.0f;
    MainWindow().ConsumeMouseDelta(deltaX, deltaY);
    MainWindow().ConsumeWheelDelta();

    // Звук продолжает обновляться: изменения громкости и режима «без звука»
    // в меню должны быть слышны сразу, даже на паузе. Машину не трогаем.
    if (simulation_) {
        const auto pose = simulation_->GetPose();
        engineSound_.Update(pose.rpm, pose.speed, false, weather_.Rain(), !settings_.muted, deltaTime);
    }
}

void Game::DrawMenu()
{
    if (!menuOpen_) return;

    // --- Главное меню: по центру экрана ---
    // Ссылка &menuOpen_ в Begin: крестик окна закрывает меню сам (ImGui
    // пишет false при нажатии на X).
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(340, 0), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Меню", &menuOpen_)) {
        const float width = ImGui::GetContentRegionAvail().x;
        ImGui::Spacing();
        if (ImGui::Button("Продолжить", ImVec2(width, 32))) menuOpen_ = false;
        if (ImGui::Button("Настройки", ImVec2(width, 32))) settingsOpen_ = true;
        if (ImGui::Button("Выход", ImVec2(width, 32))) {
            // Закрытие окна: WM_CLOSE → DestroyWindow → выход из цикла App::Run.
            PostMessage(MainWindow().Handle(), WM_CLOSE, 0, 0);
        }
        ImGui::Spacing();
        ImGui::TextDisabled("ESC — открыть или закрыть меню");
    }
    ImGui::End();

    // --- Настройки: звук и управление автомобилем ---
    ImGui::SetNextWindowSize(ImVec2(480, 0), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Настройки", &settingsOpen_)) {
        ImGui::SeparatorText("Звук");
        // Слайдер в процентах: внутреннее значение 0..1, показываем 0..100%.
        float percent = settings_.masterVolume * 100.f;
        if (ImGui::SliderFloat("Громкость", &percent, 0.f, 100.f, "%.0f%%")) {
            settings_.masterVolume = percent / 100.f;
            engineSound_.SetMasterVolume(settings_.masterVolume);
            SaveUserSettings();
        }
        if (ImGui::Checkbox("Полностью без звука (M)", &settings_.muted)) SaveUserSettings();

        ImGui::SeparatorText("Управление автомобилем");
        if (ImGui::BeginTable("bindings", 3, ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupColumn("Действие", ImGuiTableColumnFlags_WidthFixed, 190);
            ImGui::TableSetupColumn("Клавиша", ImGuiTableColumnFlags_WidthFixed, 150);
            ImGui::TableSetupColumn("##bindbtn", ImGuiTableColumnFlags_WidthFixed, 96);
            for (int action = 0; action < kActionCount; ++action) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(CarActionName(static_cast<CarAction>(action)));
                ImGui::TableSetColumnIndex(1);
                const int key = CarActionKey(settings_.car, static_cast<CarAction>(action));
                ImGui::TextUnformatted(rebinding_ == action ? "нажмите клавишу…"
                                                            : KeyName(key).c_str());
                ImGui::TableSetColumnIndex(2);
                if (rebinding_ == action) {
                    if (ImGui::Button("Отмена")) rebinding_ = -1;
                } else if (ImGui::Button("Изменить")) {
                    rebinding_ = action;
                }
            }
            ImGui::EndTable();
        }
        if (rebinding_ >= 0) {
            ImGui::TextDisabled("ESC — отмена; занятая клавиша освободит старое действие");
        }
        if (ImGui::Button("Клавиши по умолчанию")) {
            settings_.car = DefaultCarBindings();
            rebinding_ = -1;
            SaveUserSettings();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Файл настроек: settings.ini");
    }
    ImGui::End();
}

} // namespace game
