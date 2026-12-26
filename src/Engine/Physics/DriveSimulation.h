#pragma once

#include <DirectXMath.h>

#include <array>
#include <memory>
#include <span>

namespace dsim {

struct DriverInput
{
    bool throttle = false;
    bool brake = false;
    float steer = 0; // -1 влево, +1 вправо
    bool handbrake = false;
};

struct CarPose
{
    DirectX::XMMATRIX body;
    std::array<DirectX::XMMATRIX, 4> wheels; // мировые матрицы, сначала передняя ось
    std::array<bool, 4> skidding {}; // нагруженная шина скользит по дороге
    float speed = 0; // продольная скорость, м/с
    float rpm = 0;
    int gear = 0;
};

class DriveSimulation
{
public:
    static constexpr float kWheelRadius = 0.31f;
    static constexpr float kWheelWidth = 0.205f;
    static constexpr float kWheelBase = 2.56f;

    DriveSimulation();
    ~DriveSimulation();
    // Точка старта на поверхности дороги, направление от +Z к +X.
    bool Init(DirectX::XMFLOAT3 start, float yaw);
    bool AddBuilding(std::span<const DirectX::XMFLOAT2> ring, float height);
    void Reset();
    void ToggleReverse();
    void Advance(float seconds, DriverInput input);
    [[nodiscard]] CarPose GetPose() const;

private:
    // Скрываем типы SDK и порядок освобождения ресурсов внутри .cpp.
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dsim
