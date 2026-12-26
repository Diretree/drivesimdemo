#include "Hatchback.h"
#include "DriveSimulation.h"

#include <enginedrivetrain/EngineDrivetrain.h>

namespace dsim {

void ConfigureHatchback(snippetvehicle::EngineDriveVehicle& car)
{
    using namespace physx;
    // Габариты универсала, силовая установка учебной машины M9.
    auto& base = car.mBaseParams;
    const PxU32 front[] = {0, 1}, rear[] = {2, 3};
    base.axleDescription.setToDefault();
    base.axleDescription.addAxle(2, front);
    base.axleDescription.addAxle(2, rear);
    base.frame.lngAxis = PxVehicleAxes::ePosZ;
    base.frame.latAxis = PxVehicleAxes::ePosX;
    base.frame.vrtAxis = PxVehicleAxes::ePosY;
    base.scale.scale = 1;
    // Середина диапазона снаряжённой массы (1275–1395 кг). Инерция —
    // оценка по габаритам относительно предыдущей машины, не заводской замер.
    base.rigidBodyParams.mass = 1335;
    base.rigidBodyParams.moi = PxVec3(2200, 2550, 595);

    // Геометрия Аккермана: в повороте внутреннее колесо идёт по меньшей дуге.
    auto& steering = base.ackermannParams[0];
    steering.wheelIds[0] = 0;
    steering.wheelIds[1] = 1;
    steering.wheelBase = DriveSimulation::kWheelBase;
    steering.trackWidth = DriveSimulation::kTrack;
    steering.strength = 1;
    base.steerResponseParams.maxResponse = PxPi / 6; // 30 градусов
    base.brakeResponseParams[0].maxResponse = 1400; // Н·м на переднее колесо
    base.brakeResponseParams[1].maxResponse = 2300; // ручник
    base.suspensionStateCalculationParams.suspensionJounceCalculationType =
        PxVehicleSuspensionJounceCalculationType::eRAYCAST;
    base.suspensionStateCalculationParams.limitSuspensionExpansionVelocity = false;
    for (PxU32 i = 0; i < 4; ++i) {
        const bool isFront = i < 2;
        base.steerResponseParams.wheelResponseMultipliers[i] = isFront ? 1.f : 0.f;
        base.brakeResponseParams[0].wheelResponseMultipliers[i] = isFront ? 1.f : 0.63f;
        base.brakeResponseParams[1].wheelResponseMultipliers[i] = isFront ? 0.f : 1.f;
        auto& wheel = base.wheelParams[i];
        wheel.radius = DriveSimulation::kWheelRadius;
        wheel.halfWidth = DriveSimulation::kWheelWidth / 2;
        wheel.mass = 18;
        wheel.moi = 0.5f * wheel.mass * wheel.radius * wheel.radius;
        wheel.dampingRate = 0.35f;

        // Отсчёт от центра масс. При статической нагрузке пружина сжимается
        // на 12 см из полного хода 24 см. Доля веса каждой оси — 50%.
        auto& suspension = base.suspensionParams[i];
        suspension.suspensionAttachment = PxTransform(PxVec3(
            (i % 2 ? 0.5f : -0.5f) * steering.trackWidth, -0.11f,
            (isFront ? 0.5f : -0.5f) * steering.wheelBase));
        suspension.suspensionTravelDir = PxVec3(0, -1, 0);
        suspension.suspensionTravelDist = 0.24f;
        suspension.wheelAttachment = PxTransform(PxIdentity);
        auto& spring = base.suspensionForceParams[i];
        spring.sprungMass = base.rigidBodyParams.mass / 4;
        spring.stiffness = spring.sprungMass * 9.81f / 0.12f;
        spring.damping = 3200; // Н·с/м
        auto& compliance = base.suspensionComplianceParams[i];
        compliance.wheelToeAngle.addPair(0, 0);
        compliance.wheelCamberAngle.addPair(0, 0);
        compliance.suspForceAppPoint.addPair(0, PxVec3(0, -0.12f, 0));
        compliance.tireForceAppPoint.addPair(0, PxVec3(0, -0.12f, 0));

        // Настройка для сухой дороги: пик сцепления при 10% проскальзывания.
        auto& tire = base.tireForceParams[i];
        tire.restLoad = spring.sprungMass * 9.81f;
        tire.longStiff = 22000;
        tire.latStiffX = 1.8f;
        tire.latStiffY = 85000;
        tire.camberStiff = 0;
        tire.frictionVsSlip[0][0] = 0;    tire.frictionVsSlip[0][1] = 1;
        tire.frictionVsSlip[1][0] = 0.1f; tire.frictionVsSlip[1][1] = 1.05f;
        tire.frictionVsSlip[2][0] = 1;    tire.frictionVsSlip[2][1] = 0.8f;
        tire.loadFilter[0][0] = 0; tire.loadFilter[0][1] = 0;
        tire.loadFilter[1][0] = 3; tire.loadFilter[1][1] = 3;
    }

    auto& drive = car.mEngineDriveParams;
    auto& engine = drive.engineParams;
    engine.moi = 0.35f;
    engine.peakTorque = 175; // Н·м
    engine.idleOmega = 85;   // около 810 об/мин
    engine.maxOmega = 660;   // около 6300 об/мин
    engine.torqueCurve.addPair(0, 0.65f);
    engine.torqueCurve.addPair(0.55f, 1);
    engine.torqueCurve.addPair(1, 0.78f);
    engine.dampingRateFullThrottle = 0.05f;
    engine.dampingRateZeroThrottleClutchEngaged = 0.35f;
    engine.dampingRateZeroThrottleClutchDisengaged = 0.15f;
    drive.clutchCommandResponseParams.maxResponse = 10;
    drive.clutchParams.accuracyMode = PxVehicleClutchAccuracyMode::eBEST_POSSIBLE;
    drive.clutchParams.estimateIterations = 5;

    // Задний ход, нейтраль и пять передач вперёд.
    constexpr float kRatios[] = {-3.4f, 0, 3.6f, 2.1f, 1.4f, 1.03f, 0.82f};
    auto& box = drive.gearBoxParams;
    box.nbRatios = std::size(kRatios);
    box.neutralGear = 1;
    box.finalRatio = 3.9f;
    box.switchTime = 0.25f;
    drive.autoboxParams.latency = 0.6f;
    for (PxU32 i = 0; i < box.nbRatios; ++i) {
        box.ratios[i] = kRatios[i];
        drive.autoboxParams.upRatios[i] = i == box.neutralGear ? 0.15f : 0.76f;
        drive.autoboxParams.downRatios[i] = 0.31f;
    }
    // Общий модуль NVIDIA проверяет все три конфигурации. Используется
    // только multiWheel: по половине момента идёт на два передних колеса.
    drive.multiWheelDifferentialParams.setToDefault();
    drive.fourWheelDifferentialParams.setToDefault();
    drive.tankDifferentialParams.setToDefault();
    for (auto i : front) {
        auto& diff = drive.multiWheelDifferentialParams;
        diff.torqueRatios[i] = diff.aveWheelSpeedRatios[i] = 0.5f;
    }
    static_cast<PxVehicleMultiWheelDriveDifferentialParams&>(drive.fourWheelDifferentialParams)
        = drive.multiWheelDifferentialParams;
    static_cast<PxVehicleMultiWheelDriveDifferentialParams&>(drive.tankDifferentialParams)
        = drive.multiWheelDifferentialParams;

    // Разные свесы: смещаем коробку назад относительно середины базы.
    constexpr float kFront = DriveSimulation::kFront, kRear = DriveSimulation::kRear;
    constexpr float kHalfHeight = (DriveSimulation::kRoof - DriveSimulation::kClearance) / 2;
    constexpr float kCenterY = DriveSimulation::kClearance + kHalfHeight - DriveSimulation::kRideHeight;
    car.mPhysXParams.create(base.axleDescription, PxQueryFilterData(PxQueryFlag::eSTATIC),
        nullptr, nullptr, 0, 1, PxTransform(PxIdentity),
        PxVec3(DriveSimulation::kWidth / 2, kHalfHeight, (kFront + kRear) / 2),
        PxTransform(PxVec3(0, kCenterY, (kFront - kRear) / 2)));
}

} // namespace dsim
