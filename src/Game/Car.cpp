#include "Game.h"

#include <Engine/Assets/MeshIO.h>
#include <Engine/Core/Log.h>
#include <imgui.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>

namespace game {

bool Game::BuildCar()
{
    using namespace DirectX;
    using dsim::Surface;
    const std::filesystem::path folder = ExeDirectory() + L"assets\\vesta";
    // Номер часто виден под острым углом: сохраняем детали mip-цепочки.
    constexpr UINT kPlateAnisotropy = 8;
    if (!plateTexture_.LoadFromFile(device_.D3DDevice(), device_.Context(),
                                    (folder / "plate.png").wstring(),
                                    dsim::gfx::TextureColorSpace::kSrgb, kPlateAnisotropy)) return false;
    try {
        std::ifstream file(folder / "model.json");
        const auto parts = nlohmann::json::parse(file);
        uint32_t triangles = 0;
        bool bodyLoaded = false, wheelsLoaded = false;
        for (const auto& part : parts) {
            const auto name = part.at("mesh").get<std::string>();
            if (name.empty() || !std::ranges::all_of(name, [](unsigned char ch) {
                    return std::isalnum(ch) != 0;
                })) return false;
            const auto* mesh = AddMesh(dsim::MeshIO::Load((folder / (name + ".dsmesh")).wstring()));
            if (!mesh) return false;
            const auto effect = part.at("effect").get<std::string>();
            const auto rgb = part.at("color").get<std::array<float,3>>();
            const auto type = effect == "finish" ? Surface::kAutoFinish :
                              effect == "lamp" ? Surface::kRunningLight :
                              effect == "lowbeam" ? Surface::kLamp :
                              effect == "brake" ? Surface::kBrakeLight :
                              effect == "plate" ? Surface::kPlate : Surface::kSolid;
            dsim::Material material(type, {rgb[0],rgb[1],rgb[2],1}, part.at("roughness").get<float>());
            material.pbr.metallic = part.at("metal").get<float>();
            material.pbr.coat = part.value("coat", 0.f);
            if (type == Surface::kPlate) material.albedoTexture = &plateTexture_;
            const bool wheel = part.at("wheel").get<bool>();
            bodyLoaded |= !wheel;
            wheelsLoaded |= wheel;
            // Blender экспортирует кузов от уровня дороги, колесо от центра ступицы.
            // Слева разворачиваем правый диск наружу до применения позы PhysX.
            for (int node = wheel ? 1 : 0; node <= (wheel ? 4 : 0); ++node) {
                const auto local = wheel ? XMMatrixRotationY(node % 2 ? XM_PI : 0.f)
                                         : XMMatrixTranslation(0,-dsim::DriveSimulation::kRideHeight,0);
                renderObjects_.push_back({mesh,local,material});
                renderObjects_.back().carNode = node;
                triangles += mesh->GetIndexCount() / 3;
            }
        }
        dsim::LogWrite(dsim::LogLevel::Info,std::format("Vesta SW Cross: {} triangles",triangles));
        return bodyLoaded && wheelsLoaded;
    } catch (const nlohmann::json::exception& e) {
        dsim::LogWrite(dsim::LogLevel::Error, std::format("Vesta: model.json: {}",e.what()));
        return false;
    }
}

void Game::UpdateCar(float deltaTime)
{
    using namespace DirectX;
    const bool control = Driving() && !menuOpen_ && !ImGui::GetIO().WantCaptureKeyboard &&
                         GetForegroundWindow() == MainWindow().Handle();
    dsim::DriverInput input {.brake = true};
    if (profileDrive_) {
        // Первые 6 с — разгон, затем ручник и через 1,5 с обычный тормоз.
        input = {.throttle = phaseTime_ < 6, .brake = phaseTime_ >= 7.5f,
                 .handbrake = phaseTime_ >= 6 && phaseTime_ < 7.5f};
    } else if (control) {
        const auto& car = settings_.car;
        // Лёгкое нажатие педали при маневрировании на клавиатуре.
        if (input_.IsKeyDown(VK_SHIFT) && car.accelerate != VK_SHIFT && car.brake != VK_SHIFT)
            input.throttleScale = 0.08f;
        if (car.reset != 0 && input_.IsKeyJustPressed(car.reset)) {
            simulation_->Reset();
            temporalHistory_.Invalidate();
            temporalFrame_ = 0;
            motionHistoryValid_ = false;
            marking_.fill(false);
            for (auto* mark : tireMarks_) mark->maxDistance = -1;
            lookAround_ = 0;
            snapCamera_ = true;
        }
        // Направление с автоматическим выбором передачи (M12): стрелка
        // «назад» — тормоз, а почти на остановке включает R и идёт задним
        // ходом; стрелка «вперёд» симметрично возвращает D. Порог 0.4 м/с
        // взят ниже 0.5 м/с — порога внутри ToggleReverse, иначе guard не
        // пропустил бы переключение. Скорость берём ДО шага физики.
        constexpr float kGearSwitchSpeed = 0.4f;
        const bool forward = car.accelerate != 0 && input_.IsKeyDown(car.accelerate);
        const bool backward = car.brake != 0 && input_.IsKeyDown(car.brake);
        const float speed = simulation_->GetPose().speed;
        const bool inReverse = simulation_->IsReverse();
        input.steer = float(car.steerRight != 0 && input_.IsKeyDown(car.steerRight)) -
                      float(car.steerLeft != 0 && input_.IsKeyDown(car.steerLeft));
        input.handbrake = car.handbrake != 0 && input_.IsKeyDown(car.handbrake);
        input.brake = false; // катимся; тормоз включит логика направления ниже
        if (forward) {
            if (!inReverse) {
                input.throttle = true;
            } else if (speed < -kGearSwitchSpeed) {
                input.brake = true; // едем назад — гасим скорость
            } else {
                simulation_->ToggleReverse(); // почти стоим — возвращаем D
                input.throttle = true;
            }
        } else if (backward) {
            if (inReverse) {
                input.throttle = true; // уже задний ход — газ
            } else if (speed > kGearSwitchSpeed) {
                input.brake = true; // едем вперёд — тормозим
            } else {
                simulation_->ToggleReverse(); // почти стоим — включаем R
                input.throttle = true;
            }
        }
    }
    handbrake_ = input.handbrake;
    simulation_->Advance(deltaTime, input, weather_.wetness);
    const auto pose = simulation_->GetPose();
    UpdateTireMarks(pose);
    for (auto* part : carParts_) {
        const auto& parent = part->carNode == 0 ? pose.body : pose.wheels[part->carNode - 1];
        auto& data = part->instance;
        data.world = part->world * parent;
        data.worldInvTranspose = XMMatrixTranspose(XMMatrixInverse(nullptr, data.world));
        if (part->material.surface == dsim::Surface::kBrakeLight) {
            data.surface.z = input.brake || input.handbrake ? 1.f : 0.f;
        }
        part->bounds.Transform(part->lodBounds, parent);
    }
    if (Driving()) UpdateDrivingCamera(pose, deltaTime);
    else snapCamera_ = true;
    UpdateSound(pose, input.throttle && !input.brake, deltaTime);
}

void Game::UpdateDrivingCamera(const dsim::CarPose& pose, float deltaTime)
{
    using namespace DirectX;
    const auto center = pose.body.r[3];
    auto forward = pose.body.r[2];
    XMFLOAT3 eye;
    float pitch;
    if (cameraMode_ == CameraMode::kHood) {
        // Вынесено за наклонное стекло, чуть выше основания дворников.
        XMStoreFloat3(&eye, center + pose.body.r[1] * 0.72f + forward * 0.91f);
        pitch = std::asin(std::clamp(XMVectorGetY(forward), -1.f, 1.f)) - 0.10f;
    } else {
        // Задержка поворота с постоянной дистанцией: камера не проваливается
        // в машину при езде задним ходом. Кратчайшая дуга проходит и через ±π.
        if (!MainWindow().IsMouseLeftDown() && std::abs(pose.speed) > 0.5f) {
            lookAround_ *= std::exp(-4.f * deltaTime);
            inspectCar_ = false;
        }
        const float targetYaw = std::atan2(XMVectorGetX(forward), XMVectorGetZ(forward)) + lookAround_;
        const float weight = snapCamera_ ? 1.f : 1.f - std::exp(-9.f * deltaTime);
        chaseYaw_ += std::remainder(targetYaw - chaseYaw_, XM_2PI) * weight;
        forward = XMVectorSet(std::sin(chaseYaw_), 0, std::cos(chaseYaw_), 0);
        const float sideView = std::abs(std::sin(lookAround_));
        const float distance = inspectCar_ ? 5.65f : 6.1f;
        const float lift = inspectCar_ ? 0.79f : 2.15f - sideView;
        const auto position = center - forward * distance + XMVectorSet(0, lift, 0, 0);
        XMStoreFloat3(&eye, position);
        const auto target = inspectCar_ ? center + XMVectorSet(0, 0.20f, 0, 0)
                                        : center + forward * (3.4f - sideView * 2.8f);
        forward = XMVector3Normalize(target - position);
        pitch = std::asin(std::clamp(XMVectorGetY(forward), -1.f, 1.f));
    }
    const float yaw = std::atan2(XMVectorGetX(forward), XMVectorGetZ(forward));
    freeCamera_.SetPosition(eye);
    freeCamera_.Look(yaw - freeCamera_.GetYaw(), pitch - freeCamera_.GetPitch());
    snapCamera_ = false;
}

} // namespace game
