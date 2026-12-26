#include "Game.h"

#include <Engine/Assets/MeshFactory.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace game {
namespace {
using namespace DirectX;

// Сужаем стеклянную часть к крыше, наклоняя лобовое и заднее стекло.
std::unique_ptr<dsim::Mesh> CreateCabin()
{
    auto cabin = dsim::MeshFactory::CreateCube();
    auto& vertices = cabin->GetVertices();
    for (auto& vertex : vertices) {
        auto& p = vertex.position;
        const bool roof = p.y > 0;
        p.x *= roof ? 1.37f : 1.65f;
        p.y = roof ? 0.88f : 0.36f;
        p.z = p.z > 0 ? (roof ? 0.36f : 1.05f) : (roof ? -1.50f : -1.93f);
    }
    // У куба каждая грань хранит свои четыре вершины.
    for (size_t i = 0; i < vertices.size(); i += 4) {
        const auto a = XMLoadFloat3(&vertices[i].position);
        const auto b = XMLoadFloat3(&vertices[i + 1].position);
        const auto c = XMLoadFloat3(&vertices[i + 2].position);
        const auto normal = XMVector3Normalize(XMVector3Cross(b - a, c - a));
        for (size_t j = 0; j < 4; ++j) XMStoreFloat3(&vertices[i + j].normal, normal);
    }
    return cabin;
}
} // namespace

bool Game::BuildCar(const dsim::Mesh* box)
{
    using namespace DirectX;
    using dsim::Surface;
    // Вид сбоку в координатах (Z, Y) относительно центра масс, размеры в метрах.
    // Выемки вокруг осей оставляют место колёсам при ходе подвески.
    const auto* body = AddMesh(dsim::MeshFactory::CreatePrism({
        {-2.02f,-0.29f}, {-1.65f,-0.37f}, {-1.65f,-0.12f}, {-1.55f,0.07f},
        {-1.43f,0.14f}, {-1.13f,0.14f}, {-1.01f,0.07f}, {-0.91f,-0.12f},
        {-0.91f,-0.37f}, {0.91f,-0.37f}, {0.91f,-0.12f}, {1.01f,0.07f},
        {1.13f,0.14f}, {1.43f,0.14f}, {1.55f,0.07f}, {1.65f,-0.12f},
        {1.65f,-0.37f}, {2.02f,-0.29f}, {2.02f,0.13f}, {1.86f,0.27f},
        {1.04f,0.38f}, {-1.93f,0.38f}, {-2.02f,0.22f}}, 1.74f));
    const auto* cabin = AddMesh(CreateCabin());
    std::vector<XMFLOAT2> ring;
    constexpr int kSegments = 24;
    for (int i = 0; i < kSegments; ++i) {
        const float angle = XM_2PI * i / kSegments;
        ring.push_back({std::cos(angle), std::sin(angle)});
    }
    const auto* cylinder = AddMesh(dsim::MeshFactory::CreatePrism(ring, 1));
    if (!body || !cabin || !cylinder) return false;

    const dsim::Material paint(Surface::kSolid, {0.76f, 0.105f, 0.023f, 1}, 0.29f);
    const dsim::Material rubber(Surface::kSolid, {0.013f, 0.016f, 0.02f, 1});
    const dsim::Material glass(Surface::kSolid, {0.026f, 0.064f, 0.093f, 1}, 0.16f);
    const dsim::Material chrome(Surface::kSolid, {0.58f, 0.62f, 0.65f, 1}, 0.26f);
    const dsim::Material red(Surface::kBrakeLight, {0.93f, 0.012f, 0.005f, 1}, 0.24f);
    const dsim::Material white(Surface::kLamp, {0.94f, 0.97f, 1, 1}, 0.24f);
    auto add = [&](const dsim::Mesh* mesh, XMMATRIX local, const dsim::Material& material, int node = 0) {
        renderObjects_.push_back({mesh, local, material});
        renderObjects_.back().carNode = node;
    };
    auto trim = [&](XMFLOAT3 center, XMFLOAT3 size, const dsim::Material& material, float tilt = 0.f) {
        add(box, XMMatrixScaling(size.x, size.y, size.z) * XMMatrixRotationX(tilt) *
                 XMMatrixTranslationFromVector(XMLoadFloat3(&center)), material);
    };
    // Призма вытянута вдоль Y: переводим её оси (X,Y,Z) в (Z,X,Y).
    add(body, XMMatrixSet(0,0,1,0, 1,0,0,0, 0,1,0,0, -0.87f,0,0,1), paint);
    add(cabin, XMMatrixIdentity(), glass);
    trim({0, 0.89f,-0.57f}, {1.42f,0.07f,1.94f}, paint);
    trim({0, 0.85f,-1.55f}, {1.48f,0.06f,0.24f}, rubber);
    trim({0, 0.82f,-1.66f}, {0.53f,0.035f,0.035f}, red);
    trim({0, 0.48f,-1.85f}, {0.65f,0.022f,0.028f}, rubber); // задний дворник
    trim({0,-0.22f,-2.015f}, {1.71f,0.135f,0.086f}, rubber);
    trim({0,-0.12f,2.01f}, {1.46f,0.22f,0.055f}, rubber);
    trim({0,0.16f,-2.025f}, {1.6f,0.115f,0.028f}, rubber);
    trim({0,0.16f,-2.05f}, {0.11f,0.058f,0.02f}, chrome);
    trim({0,-0.036f,-2.035f}, {0.58f,0.16f,0.044f}, rubber);
    trim({0,-0.036f,-2.06f}, {0.51f,0.112f,0.018f}, chrome);
    for (float side : {-1.f, 1.f}) {
        trim({side * 0.61f,0.15f,-2.043f}, {0.45f,0.115f,0.042f}, red);
        trim({side * 0.75f,0.075f,-2.043f}, {0.17f,0.07f,0.042f}, red);
        trim({side * 0.57f,0.105f,2.013f}, {0.48f,0.11f,0.05f}, white);
        trim({side * 0.91f,0.48f,0.74f}, {0.23f,0.12f,0.16f}, rubber);
        trim({side * 0.92f,0.495f,0.75f}, {0.22f,0.10f,0.15f}, paint);
        trim({side * 0.87f,-0.31f,0}, {0.05f,0.09f,1.8f}, rubber);
        for (float z : {-1.18f,-0.14f}) {
            trim({side * 0.87f,0.28f,z}, {0.05f,0.035f,0.17f}, chrome);
        }
        // Стойки повторяют наклон боковых стёкол.
        for (float z : {-1.70f,-0.35f,0.70f}) {
            const float slope = z < -1 ? 0.83f : z > 0 ? -1.32f : 0;
            const auto pillar = XMMatrixSet(0.055f,0,0,0, -side*0.14f,0.52f,slope*0.52f,0,
                                            0,0,0.115f,0, side*0.754f,0.62f,z,1);
            add(box, pillar, z == -0.35f ? rubber : paint);
        }
    }
    for (int node = 1; node <= 4; ++node) {
        const float side = node % 2 ? -1.f : 1.f;
        const auto disc = [&](float radius, float width, float x, const dsim::Material& material) {
            add(cylinder, XMMatrixTranslation(0,-0.5f,0) * XMMatrixScaling(radius,width,radius) *
                XMMatrixRotationZ(-XM_PIDIV2) * XMMatrixTranslation(x,0,0), material, node);
        };
        disc(dsim::DriveSimulation::kWheelRadius, dsim::DriveSimulation::kWheelWidth, 0, rubber);
        disc(0.207f, 0.018f, side * 0.103f, chrome);
        disc(0.18f, 0.014f, side * 0.11f, rubber);
        for (int spoke = 0; spoke < 5; ++spoke) {
            add(box, XMMatrixScaling(0.02f,0.18f,0.04f) * XMMatrixTranslation(side*0.12f,0.09f,0) *
                XMMatrixRotationX(spoke * XM_2PI / 5), chrome, node);
        }
    }
    return true;
}

void Game::UpdateCar(float deltaTime)
{
    using namespace DirectX;
    const bool control = Driving() && !ImGui::GetIO().WantCaptureKeyboard &&
                         GetForegroundWindow() == MainWindow().Handle();
    dsim::DriverInput input {.brake = true};
    if (profileDrive_) {
        // Первые 6 с — разгон, затем ручник и через 1,5 с обычный тормоз.
        input = {.throttle = phaseTime_ < 6, .brake = phaseTime_ >= 7.5f,
                 .handbrake = phaseTime_ >= 6 && phaseTime_ < 7.5f};
    } else if (control) {
        if (input_.IsKeyJustPressed('R')) {
            simulation_->Reset();
            marking_.fill(false);
            for (auto* mark : tireMarks_) mark->maxDistance = -1;
            lookAround_ = 0;
            snapCamera_ = true;
        }
        if (input_.IsKeyJustPressed('Q')) simulation_->ToggleReverse();
        input.throttle = input_.IsKeyDown('W');
        input.brake = input_.IsKeyDown('S');
        input.steer = float(input_.IsKeyDown('D')) - float(input_.IsKeyDown('A'));
        input.handbrake = input_.IsKeyDown(VK_SPACE);
    }
    handbrake_ = input.handbrake;
    simulation_->Advance(deltaTime, input);
    const auto pose = simulation_->GetPose();
    UpdateTireMarks(pose);
    engineSound_.Update(pose.rpm, pose.speed, input.throttle && !input.brake, raining_,
                        control && !muted_, deltaTime);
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
}

void Game::UpdateDrivingCamera(const dsim::CarPose& pose, float deltaTime)
{
    using namespace DirectX;
    const auto center = pose.body.r[3];
    auto forward = pose.body.r[2];
    XMFLOAT3 eye;
    float pitch;
    if (cameraMode_ == CameraMode::kHood) {
        // Над основанием лобового стекла. Продольный наклон следует кузову.
        XMStoreFloat3(&eye, center + pose.body.r[1] * 0.72f + forward * 0.87f);
        pitch = std::asin(std::clamp(XMVectorGetY(forward), -1.f, 1.f)) - 0.10f;
    } else {
        // Задержка поворота с постоянной дистанцией: камера не проваливается
        // в машину при езде задним ходом. Кратчайшая дуга проходит и через ±π.
        if (!MainWindow().IsMouseLeftDown() && std::abs(pose.speed) > 0.5f) {
            lookAround_ *= std::exp(-4.f * deltaTime);
        }
        const float targetYaw = std::atan2(XMVectorGetX(forward), XMVectorGetZ(forward)) + lookAround_;
        const float weight = snapCamera_ ? 1.f : 1.f - std::exp(-9.f * deltaTime);
        chaseYaw_ += std::remainder(targetYaw - chaseYaw_, XM_2PI) * weight;
        forward = XMVectorSet(std::sin(chaseYaw_), 0, std::cos(chaseYaw_), 0);
        const float sideView = std::abs(std::sin(lookAround_));
        const auto position = center - forward * 6.1f + XMVectorSet(0, 2.15f - sideView, 0, 0);
        XMStoreFloat3(&eye, position);
        forward = XMVector3Normalize(center + forward * (3.4f - sideView * 2.8f) - position);
        pitch = std::asin(std::clamp(XMVectorGetY(forward), -1.f, 1.f));
    }
    const float yaw = std::atan2(XMVectorGetX(forward), XMVectorGetZ(forward));
    freeCamera_.SetPosition(eye);
    freeCamera_.Look(yaw - freeCamera_.GetYaw(), pitch - freeCamera_.GetPitch());
    snapCamera_ = false;
}

} // namespace game
