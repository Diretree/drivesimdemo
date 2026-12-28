#include "DriveSimulation.h"
#include "Wheel.h"

#include <PxPhysicsAPI.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace dsim {
namespace {
using namespace physx;
constexpr float kStep = Wheel::kStep;
constexpr float kIdle = 85; // рад/с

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
    Owner<PxRigidDynamic> body;
    std::array<Wheel, 4> wheels {};
    float steer = 0, pressure = 0;
    float engine = kIdle, shift = 0;
    int gear = 1;
    PxTransform start;
    struct Snapshot
    {
        PxTransform body;
        PxTransform wheels[4];
    } previous, current;
    float remainder = 0;
    float speed = 0;
    bool reverse = false;

    float DriveTorque(bool throttle)
    {
        constexpr float kRatios[] = {-3.4f, 0, 3.6f, 2.1f, 1.4f, 1.03f, 0.82f};
        constexpr float kFinal = 3.9f, kRedline = 660;
        const float ratio = kRatios[gear + 1] * kFinal;
        const float axle = (wheels[0].omega + wheels[1].omega) / 2;
        engine = std::clamp(std::abs(axle * ratio), kIdle, kRedline);
        const float rpmFraction = engine / kRedline;
        shift = std::max(0.f, shift - kStep);
        if (shift > 0) return 0;
        if (!reverse) {
            // Пробуксовка ведущих колёс не должна вызывать смену передачи.
            const float roadFraction = std::abs(speed * ratio) / (kWheelRadius * kRedline);
            const int next = roadFraction > 0.76f ? std::min(5, gear + 1) :
                             roadFraction < 0.31f ? std::max(1, gear - 1) : gear;
            if (next != gear) {
                gear = next;
                shift = 0.25f; // разрыв тяги при переключении
                return 0;
            }
        }
        if (!throttle || engine >= kRedline) return 0;
        // Пик 175 Н·м на 55% диапазона, открытый дифференциал делит момент поровну.
        const float curve = rpmFraction < 0.55f ? std::lerp(0.65f, 1.f, rpmFraction / 0.55f) :
            std::lerp(1.f, 0.78f, (rpmFraction - 0.55f) / 0.45f);
        // Снижаем тягу вблизи пика продольного сцепления (8–14% буксования).
        const float direction = reverse ? -1.f : 1.f;
        const float slip = std::max(direction * wheels[0].slip, direction * wheels[1].slip);
        const float traction = std::clamp((0.14f - slip) / 0.06f, 0.f, 1.f);
        return 175 * curve * ratio * traction / 2;
    }

    void Step(DriverInput input, float wetness)
    {
        previous = current;
        // При 54 км/ч остаётся четверть парковочного угла (30°).
        const float sensitivity = 1 / (1 + speed * speed / 75.f);
        const float target = input.steer * (PxPi / 6) * sensitivity;
        const float turn = 3.f * sensitivity * kStep;
        steer += std::clamp(target - steer, -turn, turn);
        // Набор давления за 0,25 с, отпускание за 0,1 с.
        pressure = std::clamp(pressure + (input.brake ? 4.f : -10.f) * kStep, 0.f, 1.f);
        const float drive = DriveTorque(input.throttle && !input.brake) *
                            std::clamp(input.throttleScale, 0.f, 1.f);
        const auto& pose = previous.body;
        const auto down = -pose.q.getBasisVector1();
        PxSweepBuffer hits[4];
        for (int i = 0; i < 4; ++i) {
            const float x = (i % 2 ? 0.5f : -0.5f) * kTrack;
            const PxVec3 mount(x, -0.11f, (i < 2 ? 0.5f : -0.5f) * kWheelBase);
            auto& hit = hits[i];
            // Сфера встречает ребро до того, как ось колеса окажется над ним.
            // Начинаем выше крепления, чтобы на сжатой подвеске не стартовать внутри камня.
            constexpr float kLift = Wheel::kTravel;
            const auto origin = pose.transform(mount) - down * kLift;
            scene->sweep(PxSphereGeometry(kWheelRadius), PxTransform(origin), down,
                         kLift + Wheel::kTravel, hit);
            auto& wheel = wheels[i];
            const float length = hit.hasBlock ? hit.block.distance - kLift : Wheel::kTravel;
            wheel.Suspend(length, hit.hasBlock);
            // Аккерман: радиус траектории уменьшается на смещение внутреннего колеса.
            const float tangent = i < 2 ? std::tan(steer) : 0;
            const float yaw = std::atan2(kWheelBase * tangent, kWheelBase - x * tangent);
            current.wheels[i] = PxTransform(mount - PxVec3(0, Wheel::kTravel - wheel.compression, 0),
                                             PxQuat(yaw, PxVec3(0, 1, 0)));
        }
        Wheel::Stabilize(wheels[0], wheels[1], 14000); // Н/м, передний стабилизатор жёстче
        Wheel::Stabilize(wheels[2], wheels[3], 10000);
        for (int i = 0; i < 4; ++i) {
            auto& wheel = wheels[i];
            auto& local = current.wheels[i];
            const auto& hit = hits[i];
            const auto arm = hit.hasBlock ? hit.block.position - pose.p : PxVec3(0);
            const auto normal = hit.hasBlock ? hit.block.normal : -down;
            const auto right = normal.cross(pose.q.rotate(local.q.getBasisVector2())).getNormalized();
            const auto forward = right.cross(normal);
            const auto velocity = body->getLinearVelocity() + body->getAngularVelocity().cross(arm);
            // Н·м на колесо: при торможении передняя ось нагружается сильнее.
            wheel.Roll(velocity.dot(forward), velocity.dot(right), i < 2 ? drive : 0,
                       pressure * (i < 2 ? 1150.f : 620.f), i >= 2 && input.handbrake, wetness);
            local.q = local.q * PxQuat(wheel.spin, PxVec3(1, 0, 0));
            if (wheel.load <= 0) continue;
            const auto force = normal * wheel.load + forward * wheel.fx + right * wheel.fy;
            body->addForce(force);
            body->addTorque(arm.cross(force)); // момент относительно центра масс
        }
        scene->simulate(kStep);
        scene->fetchResults(true);
        current.body = body->getGlobalPose();
        speed = body->getLinearVelocity().dot(current.body.q.getBasisVector2());
    }
};

DriveSimulation::DriveSimulation() = default;
DriveSimulation::~DriveSimulation() = default;

bool DriveSimulation::Init(DirectX::XMFLOAT3 start, float yaw)
{
    return Init(start, yaw, start.y);
}

bool DriveSimulation::Init(DirectX::XMFLOAT3 start, float yaw, float groundY)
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
    Owner<PxRigidStatic> ground(PxCreatePlane(*s.physics, PxPlane(0, 1, 0, -groundY), *s.material));
    if (!ground) return false;
    s.scene->addActor(*ground);
    s.scenery.push_back(std::move(ground));

    s.start = PxTransform(PxVec3(start.x, start.y + kRideHeight, start.z), PxQuat(yaw, PxVec3(0, 1, 0)));
    s.body.reset(s.physics->createRigidDynamic(s.start));
    if (!s.body) return false;
    s.body->setMass(Wheel::kMass);
    s.body->setMassSpaceInertiaTensor(PxVec3(2200, 2550, 595)); // оценка по габаритам, кг·м²
    constexpr float kHalfHeight = (kRoof - kClearance) / 2;
    constexpr float kCenterY = kClearance + kHalfHeight - kRideHeight;
    const PxBoxGeometry box(kWidth / 2, kHalfHeight, (kFront + kRear) / 2);
    auto* shape = PxRigidActorExt::createExclusiveShape(*s.body, box, *s.material);
    if (!shape) return false;
    shape->setLocalPose(PxTransform(PxVec3(0, kCenterY, (kFront - kRear) / 2)));
    shape->setFlag(PxShapeFlag::eSCENE_QUERY_SHAPE, false);
    s.scene->addActor(*s.body);
    Reset();
    return true;
}

bool DriveSimulation::AddRoad(std::span<const DirectX::XMFLOAT3> positions,
                              std::span<const uint32_t> indices)
{
    auto& s = *impl_;
    PxTriangleMeshDesc desc;
    desc.points.data = positions.data();
    desc.points.count = static_cast<PxU32>(positions.size());
    desc.points.stride = sizeof(DirectX::XMFLOAT3);
    desc.triangles.data = indices.data();
    desc.triangles.count = static_cast<PxU32>(indices.size() / 3);
    desc.triangles.stride = 3 * sizeof(uint32_t);
    if (indices.size() % 3 || !desc.isValid()) return false;
    // У рёбер профиля вершины дублируются ради разных нормалей в рендере.
    // Объединяем совпадающие позиции при подготовке геометрии PhysX.
    PxCookingParams params(s.physics->getTolerancesScale());
    params.meshPreprocessParams |= PxMeshPreprocessingFlag::eWELD_VERTICES;
    params.meshWeldTolerance = 0.0001f;
    Owner<PxTriangleMesh> mesh(PxCreateTriangleMesh(params, desc, s.physics->getPhysicsInsertionCallback()));
    Owner<PxRigidStatic> road(s.physics->createRigidStatic(PxTransform(PxIdentity)));
    if (!mesh || !road || !PxRigidActorExt::createExclusiveShape(
            *road, PxTriangleMeshGeometry(mesh.get()), *s.material)) return false;
    s.scene->addActor(*road);
    s.scenery.push_back(std::move(road));
    return true;
}

bool DriveSimulation::AddObstacle(DirectX::XMFLOAT3 center, DirectX::XMFLOAT3 size, float yaw)
{
    auto& s = *impl_;
    const PxTransform pose(PxVec3(center.x, center.y, center.z), PxQuat(yaw, PxVec3(0, 1, 0)));
    Owner<PxRigidStatic> obstacle(s.physics->createRigidStatic(pose));
    if (!obstacle) return false;
    const PxBoxGeometry box(size.x / 2, size.y / 2, size.z / 2);
    auto* shape = PxRigidActorExt::createExclusiveShape(*obstacle, box, *s.material);
    if (!shape) return false;
    shape->setFlag(PxShapeFlag::eSCENE_QUERY_SHAPE, false);
    s.scene->addActor(*obstacle);
    s.scenery.push_back(std::move(obstacle));
    return true;
}

bool DriveSimulation::AddTree(DirectX::XMFLOAT2 center, float radius)
{
    auto& s = *impl_;
    // У капсулы PhysX ось X. Ставим её вертикально от земли до высоты 3 м.
    constexpr float kHalfHeight = 1.5f;
    const PxTransform pose(PxVec3(center.x, kHalfHeight, center.y), PxQuat(PxHalfPi, PxVec3(0, 0, 1)));
    Owner<PxRigidStatic> tree(s.physics->createRigidStatic(pose));
    if (!tree) return false;
    auto* shape = PxRigidActorExt::createExclusiveShape(*tree, PxCapsuleGeometry(radius, kHalfHeight), *s.material);
    if (!shape) return false;
    shape->setFlag(PxShapeFlag::eSCENE_QUERY_SHAPE, false);
    s.scene->addActor(*tree);
    s.scenery.push_back(std::move(tree));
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
    auto& body = *s.body;
    body.setGlobalPose(s.start);
    body.setLinearVelocity(PxVec3(0));
    body.setAngularVelocity(PxVec3(0));
    s.wheels = {};
    s.steer = s.pressure = s.shift = 0;
    s.gear = 1;
    s.reverse = false;
    s.remainder = s.speed = 0;
    s.current.body = s.start;
    for (auto& wheel : s.current.wheels) wheel = PxTransform(PxIdentity);
    s.Step({}, 0); // первая поза колёс нужна до начала отрисовки
    s.previous = s.current;
}

void DriveSimulation::ToggleReverse()
{
    if (std::abs(impl_->speed) >= 0.5f) return;
    impl_->reverse = !impl_->reverse;
    impl_->gear = impl_->reverse ? -1 : 1;
    impl_->shift = 0;
}

bool DriveSimulation::IsReverse() const
{
    return impl_->reverse;
}

void DriveSimulation::Advance(float seconds, DriverInput input, float wetness)
{
    auto& s = *impl_;
    // После паузы на перемещение окна не пытаемся догнать всё пропущенное время.
    s.remainder += std::clamp(seconds, 0.f, 0.1f);
    while (s.remainder >= kStep) {
        s.Step(input, std::clamp(wetness, 0.f, 1.f));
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
        const auto& wheel = s.wheels[i];
        pose.grounded[i] = wheel.load > 0;
        // Пороги для визуального эффекта: скольжение больше 25% или увод
        // около 10 градусов. На парковочной скорости следов не оставляем.
        pose.skidding[i] = wheel.load > 0 && std::abs(s.speed) > 2.f &&
            (std::abs(wheel.slip) > 0.25f || std::abs(wheel.angle) > 0.18f);
    }
    pose.speed = s.speed;
    pose.rpm = s.engine * (60 / PxTwoPi);
    pose.gear = s.shift > 0 ? 0 : s.gear;
    return pose;
}

} // namespace dsim
