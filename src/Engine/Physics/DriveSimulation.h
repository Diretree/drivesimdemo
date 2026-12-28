#pragma once

#include <DirectXMath.h>

#include <array>
#include <cstdint>
#include <memory>
#include <span>

namespace dsim {

struct DriverInput
{
    bool throttle = false;
    bool brake = false;
    float steer = 0; // -1 влево, +1 вправо
    bool handbrake = false;
    float throttleScale = 1; // доля тяги при нажатом газе
};

struct CarPose
{
    DirectX::XMMATRIX body;
    std::array<DirectX::XMMATRIX, 4> wheels; // мировые матрицы, сначала передняя ось
    std::array<bool, 4> grounded {};
    std::array<bool, 4> skidding {}; // нагруженная шина скользит по дороге
    float speed = 0; // продольная скорость, м/с
    float rpm = 0;
    int gear = 0;
};

class DriveSimulation
{
public:
    // Vesta SW Cross: 205/50 R17. Статическая высота центра масс включает
    // расстояние от оси до крепления (11 см) и ход под нагрузкой (12 см).
    static constexpr float kWheelWidth = 0.205f;
    static constexpr float kWheelRadius = 17 * 0.0254f / 2 + kWheelWidth * 0.50f;
    static constexpr float kWheelBase = 2.635f;
    static constexpr float kTrack = 1.524f;
    static constexpr float kWidth = 1.785f;
    static constexpr float kRoof = 1.526f;
    static constexpr float kHeight = 1.537f; // по антенне
    static constexpr float kClearance = 0.203f;
    static constexpr float kRideHeight = kWheelRadius + 0.23f;
    // Начало координат кузова — середина базы. К половине базы добавляем
    // свес от соответствующей оси по размерной схеме SW Cross.
    static constexpr float kFront = kWheelBase / 2 + 0.862f;
    static constexpr float kRear = kWheelBase / 2 + 0.927f;

    DriveSimulation();
    ~DriveSimulation();
    // Точка старта на поверхности дороги, направление от +Z к +X.
    bool Init(DirectX::XMFLOAT3 start, float yaw);
    bool Init(DirectX::XMFLOAT3 start, float yaw, float groundY);
    bool AddRoad(std::span<const DirectX::XMFLOAT3> positions, std::span<const uint32_t> indices);
    bool AddBuilding(std::span<const DirectX::XMFLOAT2> ring, float height);
    // Неподвижные препятствия, по которым колёса не должны ездить.
    bool AddObstacle(DirectX::XMFLOAT3 center, DirectX::XMFLOAT3 size, float yaw);
    bool AddTree(DirectX::XMFLOAT2 center, float radius);
    void Reset();
    void ToggleReverse();
    // Задний ход сейчас включён? ToggleReverse переключает его только почти
    // на остановке (|speed| < 0.5 м/с) — см. реализацию в DriveSimulation.cpp.
    [[nodiscard]] bool IsReverse() const;
    void Advance(float seconds, DriverInput input, float wetness = 0);
    [[nodiscard]] CarPose GetPose() const;

private:
    // Скрываем типы SDK и порядок освобождения ресурсов внутри .cpp.
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dsim
