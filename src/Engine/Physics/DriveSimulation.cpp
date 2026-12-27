#include "DriveSimulation.h"
#include "Hatchback.h"

#include <PxPhysicsAPI.h>
#include <enginedrivetrain/EngineDrivetrain.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace dsim {
namespace {
using namespace physx;
constexpr float kStep = 1.f / 120;

struct ReleasePhysX
{
    template<class T> void operator()(T* resource) const { resource->release(); }
};
template<class T> using Owner = std::unique_ptr<T, ReleasePhysX>;

// Физика и рендер используют одинаковые численные оси: +Z вперёд, +Y вверх.
// Интерполируем поворот кватернионом: линейная смесь матриц исказила бы кузов.
DirectX::XMMATRIX Interpolate(const PxTransform& a, const PxTransform& b, float t)
{
    using namespace DirectX;
    const auto p = a.p + (b.p - a.p) * t;
    const auto q = XMQuaternionSlerp(XMVectorSet(a.q.x, a.q.y, a.q.z, a.q.w),
                                     XMVectorSet(b.q.x, b.q.y, b.q.z, b.q.w), t);
    return XMMatrixRotationQuaternion(q) * XMMatrixTranslation(p.x, p.y, p.z);
}
} // namespace

struct DriveSimulation::Impl
{
    // Поля уничтожаются снизу вверх: foundation живёт дольше всех объектов SDK.
    PxDefaultAllocator allocator;
    PxDefaultErrorCallback errors;
    Owner<PxFoundation> foundation;
    Owner<PxPhysics> physics;
    Owner<PxDefaultCpuDispatcher> dispatcher;
    Owner<PxScene> scene;
    Owner<PxMaterial> material;
    std::vector<Owner<PxRigidStatic>> scenery;
    bool extension = false;
    snippetvehicle::EngineDriveVehicle car {};
    PxVehiclePhysXSimulationContext context;
    PxTransform start;
    struct Snapshot
    {
        PxTransform body;
        PxTransform wheels[4];
    } previous, current;
    float remainder = 0;
    float speed = 0;
    bool reverse = false;

    ~Impl()
    {
        if (car.mPhysXState.physxActor.rigidBody) car.destroy();
        if (extension) PxCloseVehicleExtension();
    }

    void Step(DriverInput input)
    {
        auto& command = car.mCommandState;
        // С клавиатуры ограничиваем скорость руля и уменьшаем угол на ходу.
        // При 15 м/с (54 км/ч) доступна четверть парковочного угла.
        const float target = input.steer / (1 + speed * speed / 75.f);
        const float turn = 3.f * kStep;
        command.steer += std::clamp(target - command.steer, -turn, turn);
        command.throttle = input.throttle && !input.brake ? 1.f : 0.f;
        command.nbBrakes = 2;
        command.brakes[0] = input.brake ? 1.f : 0.f;
        command.brakes[1] = input.handbrake ? 1.f : 0.f;
        // На первой передаче холостые обороты соответствуют примерно 1,9 м/с.
        // Размыкаем сцепление перед остановкой, иначе мотор тянет сквозь тормоз.
        car.mTransmissionCommandState.clutch =
            command.throttle == 0 && std::abs(speed) < 2.2f ? 1.f : 0.f;
        car.mTransmissionCommandState.targetGear = reverse ? 0u :
            PxVehicleEngineDriveTransmissionCommandState::eAUTOMATIC_GEAR;

        previous = current;
        car.step(kStep, context);
        scene->simulate(kStep);
        scene->fetchResults(true);
        auto& body = *car.mPhysXState.physxActor.rigidBody;
        current.body = body.getGlobalPose();
        speed = body.getLinearVelocity().dot(current.body.q.getBasisVector2());
        for (int i = 0; i < 4; ++i) {
            current.wheels[i] = car.mBaseState.wheelLocalPoses[i].localPose;
        }
    }
};

DriveSimulation::DriveSimulation() = default;
DriveSimulation::~DriveSimulation() = default;

bool DriveSimulation::Init(DirectX::XMFLOAT3 start, float yaw)
{
    impl_ = std::make_unique<Impl>();
    auto& s = *impl_;
    s.foundation.reset(PxCreateFoundation(PX_PHYSICS_VERSION, s.allocator, s.errors));
    if (!s.foundation) return false;
    s.physics.reset(PxCreatePhysics(PX_PHYSICS_VERSION, *s.foundation, PxTolerancesScale()));
    if (!s.physics) return false;
    s.dispatcher.reset(PxDefaultCpuDispatcherCreate(0)); // всё на вызывающем потоке
    if (!s.dispatcher) return false;
    PxSceneDesc desc(s.physics->getTolerancesScale());
    desc.gravity = PxVec3(0, -9.81f, 0);
    desc.cpuDispatcher = s.dispatcher.get();
    desc.filterShader = PxDefaultSimulationFilterShader;
    s.scene.reset(s.physics->createScene(desc));
    s.material.reset(s.physics->createMaterial(0.7f, 0.6f, 0.05f));
    if (!s.scene || !s.material) return false;
    Owner<PxRigidStatic> ground(PxCreatePlane(*s.physics, PxPlane(0, 1, 0, -start.y), *s.material));
    if (!ground) return false;
    s.scene->addActor(*ground);
    s.scenery.push_back(std::move(ground));

    s.extension = PxInitVehicleExtension(*s.foundation);
    if (!s.extension) return false;
    ConfigureHatchback(s.car);
    if (!s.car.initialize(*s.physics, PxCookingParams(s.physics->getTolerancesScale()),
                          *s.material, snippetvehicle::EngineDriveVehicle::eDIFFTYPE_MULTIWHEELDRIVE)) {
        return false;
    }
    // Пример SDK создаёт формы без флагов. В столкновениях участвует кузов,
    // а контакт шин с дорогой уже обрабатывают компоненты подвески.
    auto& body = *s.car.mPhysXState.physxActor.rigidBody;
    PxShape* shapes[5];
    const auto count = body.getShapes(shapes, 5);
    bool foundBox = false;
    for (PxU32 i = 0; i < count; ++i) {
        if (shapes[i]->getGeometry().getType() == PxGeometryType::eBOX) {
            shapes[i]->setFlag(PxShapeFlag::eSIMULATION_SHAPE, true);
            foundBox = true;
        }
    }
    if (!foundBox) return false;
    s.start = PxTransform(PxVec3(start.x, start.y + kRideHeight, start.z), PxQuat(yaw, PxVec3(0, 1, 0)));
    s.car.setUpActor(*s.scene, s.start, "Vesta SW Cross");
    s.context.setToDefault();
    s.context.frame = s.car.mBaseParams.frame;
    s.context.gravity = desc.gravity;
    s.context.physxScene = s.scene.get();
    s.context.physxActorUpdateMode = PxVehiclePhysXActorUpdateMode::eAPPLY_ACCELERATION;
    Reset();
    return true;
}

bool DriveSimulation::AddBuilding(std::span<const DirectX::XMFLOAT2> ring, float height)
{
    auto& s = *impl_;
    Owner<PxRigidStatic> walls(s.physics->createRigidStatic(PxTransform(PxIdentity)));
    if (!walls) return false;
    // Одна коробка на стену, чтобы сохранить проезды у Г- и П-образных домов.
    constexpr float kHalfThickness = 0.08f;
    for (size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        const float dx = b.x - a.x, dz = b.y - a.y;
        const float length = std::hypot(dx, dz);
        if (length < 0.01f) continue;
        const PxBoxGeometry box(kHalfThickness, height / 2, length / 2 + kHalfThickness);
        auto* shape = PxRigidActorExt::createExclusiveShape(*walls, box, *s.material);
        if (!shape) return false;
        shape->setLocalPose(PxTransform(PxVec3((a.x + b.x) / 2, height / 2, (a.y + b.y) / 2),
                                        PxQuat(std::atan2(dx, dz), PxVec3(0, 1, 0))));
        shape->setFlag(PxShapeFlag::eSCENE_QUERY_SHAPE, false); // лучам колёс нужна только земля
    }
    s.scene->addActor(*walls);
    s.scenery.push_back(std::move(walls));
    return true;
}

void DriveSimulation::Reset()
{
    auto& s = *impl_;
    auto& body = *s.car.mPhysXState.physxActor.rigidBody->is<PxRigidDynamic>();
    body.setGlobalPose(s.start);
    body.setLinearVelocity(PxVec3(0));
    body.setAngularVelocity(PxVec3(0));
    s.car.mBaseState.setToDefault();
    s.car.mCommandState.setToDefault();
    auto& drive = s.car.mEngineDriveState;
    drive.setToDefault();
    drive.gearboxState.currentGear = drive.gearboxState.targetGear =
        s.car.mEngineDriveParams.gearBoxParams.neutralGear + 1;
    s.reverse = false;
    s.remainder = s.speed = 0;
    s.current.body = s.start;
    for (auto& wheel : s.current.wheels) wheel = PxTransform(PxIdentity);
    s.Step({.brake = true}); // первая поза колёс нужна до начала отрисовки
    s.previous = s.current;
}

void DriveSimulation::ToggleReverse()
{
    if (std::abs(impl_->speed) < 0.5f) impl_->reverse = !impl_->reverse;
}

bool DriveSimulation::IsReverse() const
{
    return impl_->reverse;
}

void DriveSimulation::Advance(float seconds, DriverInput input)
{
    auto& s = *impl_;
    // После паузы на перемещение окна не пытаемся догнать всё пропущенное время.
    s.remainder += std::clamp(seconds, 0.f, 0.1f);
    while (s.remainder >= kStep) {
        s.Step(input);
        s.remainder -= kStep;
    }
}

CarPose DriveSimulation::GetPose() const
{
    const auto& s = *impl_;
    const float t = s.remainder / kStep;
    CarPose pose;
    pose.body = Interpolate(s.previous.body, s.current.body, t);
    for (size_t i = 0; i < pose.wheels.size(); ++i) {
        pose.wheels[i] = Interpolate(s.previous.wheels[i], s.current.wheels[i], t) * pose.body;
        const auto& state = s.car.mBaseState;
        const auto& slip = state.tireSlipStates[i].slips;
        // Пороги для визуального эффекта: скольжение больше 25% или увод
        // около 10 градусов. На парковочной скорости следов не оставляем.
        pose.skidding[i] = state.tireGripStates[i].load > 0 && std::abs(s.speed) > 2.f &&
            (std::abs(slip[PxVehicleTireDirectionModes::eLONGITUDINAL]) > 0.25f ||
             std::abs(slip[PxVehicleTireDirectionModes::eLATERAL]) > 0.18f);
    }
    pose.speed = s.speed;
    pose.rpm = s.car.mEngineDriveState.engineState.rotationSpeed * (60 / PxTwoPi);
    pose.gear = int(s.car.mEngineDriveState.gearboxState.currentGear)
              - int(s.car.mEngineDriveParams.gearBoxParams.neutralGear);
    return pose;
}

} // namespace dsim
