#include "Game.h"
#include "Boulevard.h"
#include "RoadNetwork.h"
#include "Vegetation.h"

#include <Engine/Core/HrCheck.h>
#include <Engine/Core/Log.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <format>
#include <numeric>
#include <tuple>

namespace game {
namespace {

// В DX11 видимый объём задан неравенствами -w <= x,y <= w и 0 <= z <= w.
// При умножении строки на матрицу каждая координата — скалярное произведение
// со столбцом. Складывая столбцы, получаем плоскости в мировых координатах.
struct Frustum
{
    struct Plane
    {
        DirectX::XMFLOAT4 equation;
        DirectX::XMFLOAT3 absNormal;
    };
    Plane planes[6];

    explicit Frustum(const DirectX::XMMATRIX& viewProj)
    {
        using namespace DirectX;
        const auto m = XMMatrixTranspose(viewProj);
        const XMVECTOR equations[] = {
            m.r[3] + m.r[0], m.r[3] - m.r[0], m.r[3] + m.r[1],
            m.r[3] - m.r[1], m.r[2], m.r[3] - m.r[2]
        };
        for (size_t i = 0; i < std::size(planes); ++i) {
            XMStoreFloat4(&planes[i].equation, equations[i]);
            XMStoreFloat3(&planes[i].absNormal, XMVectorAbs(equations[i]));
        }
    }

    bool Outside(const DirectX::BoundingBox& box) const
    {
        // Проецируем центр и полуразмеры на нормаль. Если даже дальняя
        // точка снаружи, весь объект невидим. Нужен лишь знак, масштаб
        // одинаков у обоих слагаемых, поэтому нормализация не нужна.
        const auto& c = box.Center;
        const auto& e = box.Extents;
        for (const auto& [n, a] : planes) {
            const float center = c.x * n.x + c.y * n.y + c.z * n.z + n.w;
            const float radius = e.x * a.x + e.y * a.y + e.z * a.z;
            if (center + radius < 0) return true;
        }
        return false;
    }
};

// Расстояние до ближайшей точки коробки: длинный дом не исчезнет из-за
// того, что его центр уже далеко, пока мы стоим у торца.
float DistanceSquared(const DirectX::BoundingBox& box, const DirectX::XMFLOAT3& eye)
{
    using namespace DirectX;
    const auto offset = XMVectorAbs(XMLoadFloat3(&eye) - XMLoadFloat3(&box.Center));
    const auto delta = XMVectorMax(offset - XMLoadFloat3(&box.Extents), XMVectorZero());
    return XMVectorGetX(XMVector3LengthSq(delta));
}

} // namespace

bool Game::InitInstances()
{
    using namespace DirectX;
    if (renderObjects_.empty() || renderObjects_.size() > UINT_MAX / sizeof(InstanceData)) {
        return false;
    }
    // Внутри пары меш/текстура собираем рядом детали одного дома с одинаковой
    // дальностью. Границы скопированы при создании деталей — сравниваем точно.
    const auto detailKey = [](const RenderObject& object) {
        const auto& c = object.lodBounds.Center;
        const auto& e = object.lodBounds.Extents;
        return std::tie(c.x, c.y, c.z, e.x, e.y, e.z, object.maxDistance, object.treeLevel);
    };
    std::sort(renderObjects_.begin(), renderObjects_.end(), [&](const auto& a, const auto& b) {
        if (a.mesh != b.mesh) return std::less<>{}(a.mesh, b.mesh);
        if (a.material.albedoTexture != b.material.albedoTexture)
            return std::less<>{}(a.material.albedoTexture, b.material.albedoTexture);
        return detailKey(a) < detailKey(b);
    });
    // После сортировки экземпляры одного меша идут подряд. Границы Tevy
    // по тысячам вершин достаточно вычислить один раз для каждого меша.
    const dsim::Mesh* previousMesh = nullptr;
    BoundingBox local;
    for (auto& object : renderObjects_) {
        const float determinant = XMVectorGetX(XMMatrixDeterminant(object.world));
        if (determinant == 0.0f || !std::isfinite(determinant)) {
            dsim::LogWrite(dsim::LogLevel::Error, "Scene: invalid world transform");
            return false;
        }
        if (previousMesh != object.mesh) {
            previousMesh = object.mesh;
            const auto& vertices = object.mesh->GetVertices();
            BoundingBox::CreateFromPoints(local, vertices.size(), &vertices.front().position,
                                          sizeof(dsim::MeshVertex));
        }
        local.Transform(object.bounds, object.world);
        if (object.material.surface == dsim::Surface::kSprig || object.material.surface == dsim::Surface::kBark ||
            object.material.surface == dsim::Surface::kBirch || object.material.surface == dsim::Surface::kBlade) {
            // Запас на отклонение вершины при порывах.
            object.bounds.Extents.x += 0.65f;
            object.bounds.Extents.z += 0.35f;
        }
        // После сортировки вектор сцены больше не меняет размер. У машины
        // world и bounds остаются локальными относительно кузова или колеса.
        if (object.carNode >= 0) carParts_.push_back(&object);
        if (object.material.surface == dsim::Surface::kSkid) tireMarks_.push_back(&object);
        if (object.lodBounds.Extents.y == 0) object.lodBounds = object.bounds;
        if (object.treeLevel != RenderObject::TreeLevel::kNone) {
            // Единый центр после сдвига посадки: ствол и листва меняют
            // модель в одном кадре, хотя габариты их мешей различаются.
            XMStoreFloat3(&object.lodBounds.Center, object.world.r[3]);
            object.lodBounds.Extents = {0, 0, 0};
        }
        const auto& m = object.material;
        object.instance = {
            object.world, XMMatrixTranspose(XMMatrixInverse(nullptr, object.world)), m.baseColor,
            { m.pbr.metallic, m.pbr.roughness, m.specularStrength, m.shininess },
            { static_cast<float>(m.surface), XMMatrixIsIdentity(object.world) ? 0.0f : 1.0f, 0, m.pbr.coat }
        };
        // Отрицательное значение зарезервировано для частей машины:
        // остальные значения surface.y у неё не используются.
        if (object.carNode >= 0) object.instance.surface.y = -1.f;
        // Координата разметки совпадает с центром понижений с обеих сторон.
        if (m.surface == dsim::Surface::kRoad) {
            object.instance.surface.z = kCrossing;
            // Участок подхода на наклонной обочине: поперечная ось,
            // проекция центра и полуширина в метрах.
            object.instance.baseColor = {};
            for (const auto& area : forecourts_) {
                if (!area.school) continue;
                const auto a = area.entrance, d = area.direction;
                object.instance.baseColor = {-d.y, d.x, a.y*d.x-a.x*d.y, area.width/2};
            }
        }
        // Цвет земли берётся из карт покрытия, свободные каналы задают тропу.
        if (m.surface == dsim::Surface::kGrass)
            object.instance.baseColor = {kTrailStart.x, kTrailStart.y, kTrailEnd.x, kTrailEnd.y};
    }
    // Кузов, колёса и следы меняют координаты независимо друг от друга.
    const auto fixed = [](const RenderObject& o) {
        return o.carNode < 0 && o.material.surface != dsim::Surface::kSkid;
    };
    for (auto& object : renderObjects_) {
        if (!detailGroups_.empty() && fixed(object) && fixed(*detailGroups_.back().first) &&
            detailKey(object) == detailKey(*detailGroups_.back().first)) {
            ++detailGroups_.back().count;
        } else {
            detailGroups_.push_back({&object, 1});
        }
    }
    dsim::LogWrite(dsim::LogLevel::Info, std::format("Scene LOD groups: {}", detailGroups_.size()));
    nearby_.reserve(renderObjects_.size());
    visible_.reserve(renderObjects_.size());
    D3D11_BUFFER_DESC desc {};
    desc.ByteWidth = static_cast<UINT>(renderObjects_.size() * sizeof(InstanceData));
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ID3D11Buffer* buffer = nullptr;
    DSIM_REQUIRE(device_.D3DDevice()->CreateBuffer(&desc, nullptr, &buffer));
    instanceBuffer_.Attach(buffer);
    return true;
}

void Game::SelectDetailLevels(const DirectX::XMFLOAT3& eye)
{
    // Общий выбор LOD для геометрии и всех карт теней: скрытый балкон
    // нигде не бросает тень и расстояние считаем один раз за кадр.
    nearby_.clear();
    for (const auto& [first, count] : detailGroups_) {
        const float range = first->maxDistance;
        const float distanceSq = culling_ ? DistanceSquared(first->lodBounds, eye) : 0;
        if (range < 0 || distanceSq > range * range) continue;
        constexpr float kTreeSwitch = 200.f;
        if (first->treeLevel != RenderObject::TreeLevel::kNone &&
            (first->treeLevel == RenderObject::TreeLevel::kNear) != (distanceSq < kTreeSwitch*kTreeSwitch))
            continue;
        // Последняя четверть дистанции: плавно уменьшаем высоту травы,
        // покрытие листвы или глубину выступов на фасаде.
        const float fade = range > 0 && distanceSq > 0.5625f * range * range
            ? std::clamp(4.f * std::sqrt(distanceSq) / range - 3.f, 0.f, 1.f) : 0.f;
        const float inset = fade * fade * (3 - 2 * fade);
        for (size_t i = 0; i < count; ++i) {
            auto& object = first[i];
            if (object.material.surface == dsim::Surface::kSignal) {
                const int code = static_cast<int>(object.material.baseColor.w);
                object.instance.surface.z = code % 3 == static_cast<int>(SignalLight(signalTime_, code >= 3))
                    ? 1.f : 0.f;
            } else if (object.material.surface == dsim::Surface::kSprig) {
                // На дальних mip-уровнях альфа усредняется с прозрачным
                // фоном. Понижаем порог, иначе с высоты видны одни стволы.
                const float distance = std::sqrt(distanceSq);
                const float cutoff = object.material.albedoTexture == &sprig_ ? 0.38f :
                    std::lerp(0.5f, 0.17f, std::clamp((distance-75)/310, 0.f, 1.f));
                object.instance.surface.z = std::lerp(cutoff, 1.01f, inset);
            } else if (object.material.surface == dsim::Surface::kBlade) {
                if (inset >= 0.99f) continue;
                object.instance.world.r[1] = DirectX::XMVectorScale(object.world.r[1], 1 - inset);
            } else if (object.facadeDepthRatio > 0) {
                if (inset >= 0.99f) continue;
                auto& world = object.instance.world;
                const auto axis = object.world.r[2];
                world.r[2] = DirectX::XMVectorScale(axis, 1 - inset);
                world.r[3] = DirectX::XMVectorMultiplyAdd(axis,
                    DirectX::XMVectorReplicate(object.facadeDepthRatio * inset), object.world.r[3]);
            }
            nearby_.push_back(&object);
        }
    }
    sceneStats_.distant = static_cast<uint32_t>(renderObjects_.size() - nearby_.size());
}

void Game::DrawInstances(const DirectX::XMMATRIX& viewProj, bool shadow, DrawStats& stats,
                         bool capture, bool coarseShadow)
{
    const Frustum frustum(viewProj);
    visible_.clear();
    for (const auto* object : nearby_) {
        if (capture && object->carNode >= 0) continue;
        if (coarseShadow && object->facadeDepthRatio > 0) continue;
        const auto type = object->material.surface;
        // Тонкие травинки меньше текселя карты теней, тень даёт основной слой.
        if (shadow && type == dsim::Surface::kBlade &&
            (coarseShadow || object->maxDistance == kFineGrassRange)) continue;
        if (shadow && (type == dsim::Surface::kGrass || type == dsim::Surface::kPaving ||
                       type == dsim::Surface::kRoad || type == dsim::Surface::kStreet ||
                       type == dsim::Surface::kSkid)) {
            continue;
        }
        const auto& bounds = object->carNode >= 0 ? object->lodBounds : object->bounds;
        if (culling_ && frustum.Outside(bounds)) {
            ++stats.outside;
            continue;
        }
        visible_.push_back(object);
    }
    if (visible_.empty()) return;

    // DISCARD позволяет драйверу выдать свежую память, пока предыдущий
    // каскад ещё использует старые данные. Одна запись буфера на проход.
    auto* context = device_.Context();
    D3D11_MAPPED_SUBRESOURCE mapped {};
    if (FAILED(context->Map(instanceBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        dsim::LogWrite(dsim::LogLevel::Error, "Failed to map instance buffer");
        return;
    }
    auto* dest = static_cast<std::byte*>(mapped.pData);
    for (const auto* object : visible_) {
        const auto& data = object->instance;
        const auto& prevWorld = motionHistoryValid_ && object->carNode >= 0 ? data.prevWorld : data.world;
        constexpr size_t kPrevOffset = offsetof(InstanceData, prevWorld);
        std::memcpy(dest, &data, kPrevOffset);
        std::memcpy(dest + kPrevOffset, &prevWorld, sizeof(prevWorld));
        dest += sizeof(InstanceData);
    }
    context->Unmap(instanceBuffer_.Get(), 0);

    // В каскадах 45–220 и 220–1250 м мелкие ветви меньше текселя.
    // У LOD2 те же текстуры, корень и матрица ветра, что и у LOD1.
    const auto passMesh = [coarseShadow](const RenderObject* o) {
        return coarseShadow && o->shadowLod ? o->shadowLod : o->mesh;
    };
    for (UINT first = 0; first < visible_.size();) {
        const auto* mesh = passMesh(visible_[first]);
        const auto* texture = visible_[first]->material.albedoTexture;
        UINT end = first + 1;
        while (end < visible_.size() && passMesh(visible_[end]) == mesh &&
               visible_[end]->material.albedoTexture == texture) {
            ++end;
        }
        const bool cutout = visible_[first]->material.surface == dsim::Surface::kSprig;
        if (shadow && cutout) context->PSSetShader(foliageShadow_.Get(), nullptr, 0);
        if ((!shadow || cutout) && texture) {
            auto* view = texture->View();
            auto* sampler = texture->Sampler();
            context->PSSetShaderResources(0, 1, &view);
            context->PSSetSamplers(0, 1, &sampler);
        }
        ID3D11Buffer* buffers[] = { mesh->GetVertexBuffer(), instanceBuffer_.Get() };
        const UINT strides[] = { sizeof(dsim::MeshVertex), sizeof(InstanceData) };
        const UINT offsets[] = { 0, 0 };
        context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
        context->IASetIndexBuffer(mesh->GetIndexBuffer(), DXGI_FORMAT_R32_UINT, 0);
        const UINT count = end - first;
        context->DrawIndexedInstanced(mesh->GetIndexCount(), count, 0, 0, first);
        if (shadow && cutout) context->PSSetShader(nullptr, nullptr, 0);
        ++stats.draws;
        stats.instances += count;
        stats.vertices += mesh->GetVertexCount() * count;
        first = end;
    }
}

void Game::ProfileCity(float deltaTime)
{
    // deltaTime относится к ПРЕДЫДУЩЕМУ кадру, включая Present. После
    // переключения камеры даём полсекунды на прогрев.
    constexpr float kWarmup = 0.5f;
    constexpr float kDuration[] = {3, 8, 8};
    constexpr const char* kNames[] = {"overview", "street", "night"};
    if (measureFrame_) {
        frameTimes_.push_back(deltaTime);
        profileDraws_ += sceneStats_.draws + shadowStats_.draws;
        profileVertices_ += sceneStats_.vertices + shadowStats_.vertices;
        profileShadowVertices_ += shadowStats_.vertices;
    }
    phaseTime_ += deltaTime;
    measureFrame_ = phaseTime_ >= kWarmup;
    const float duration = (profileTrees_ || profileSchool_) ? 8.f : profileDrive_ ? 10.f : kDuration[profilePhase_];
    if (phaseTime_ >= kWarmup + duration && !frameTimes_.empty()) {
        const auto count = frameTimes_.size();
        const double seconds = std::accumulate(frameTimes_.begin(), frameTimes_.end(), 0.0);
        std::sort(frameTimes_.begin(), frameTimes_.end());
        const auto percentile = [&](size_t p) { return frameTimes_[(count - 1) * p / 100] * 1000; };
        // Записываем фактическую высоту солнца: profile-city меняет её напрямую,
        // поэтому только показание часов не описывает освещение каждой фазы.
        dsim::LogWrite(dsim::LogLevel::Info, std::format(
            "Profile conditions: sun height {:.3f}, rain {:.3f}, wetness {:.3f}, clouds {}, "
            "shadows {}, stabilized {}, full shadow geometry {}, SSAO {}, bloom {}, FXAA {}, PBR {}, VSync {}, experimental TAA {}",
            clock_.sunElevation, weather_.Rain(), weather_.wetness, cloudsEnabled_,
            shadowsEnabled_, stableShadows_, fullShadowGeometry_, ssaoEnabled_, bloomEnabled_,
            fxaaEnabled_ && !(experimentalTaa_ && !debugShadow_ && !debugNormals_ && !debugGeometry_), usePbr_,
            !profile1440_ || profileVsync_, experimentalTaa_));
        dsim::LogWrite(dsim::LogLevel::Info, std::format(
            "Profile {}: {}x{}, {} frames, {:.1f} FPS, p95 {:.2f} ms, p99 {:.2f} ms, avg {} draws / {} vertices ({} scene + {} CSM)",
            profileSchool_ ? "school" : profileTrees_ ? "trees" : profileDrive_ ? "drive" : kNames[profilePhase_],
            device_.Width(), device_.Height(), count,
            static_cast<double>(count) / seconds, percentile(95), percentile(99), profileDraws_ / count,
            profileVertices_ / count, (profileVertices_ - profileShadowVertices_) / count,
            profileShadowVertices_ / count));
        measureFrame_ = false;
        profiler_.Report();
        if (profileSchool_ || profileTrees_ || profileDrive_ || ++profilePhase_ == std::size(kDuration)) {
            profiling_ = false;
            PostMessageW(MainWindow().Handle(), WM_CLOSE, 0, 0);
            return;
        }
        phaseTime_ = 0;
        frameTimes_.clear();
        profileDraws_ = profileVertices_ = profileShadowVertices_ = 0;
    }
    if (profileDrive_ || profileSchool_) return;
    if (profileTrees_) {
        // Камера на краю тротуара, 12 м/с в сторону перехода, взгляд вдоль тополей.
        const float x = 4 + 12 * (std::max)(phaseTime_ - kWarmup, 0.f);
        clock_.sunElevation = 0.946f;
        SetCityView({x, 1.8f, -2.2f - 0.142f * x}, 2.02f, 0.13f);
        return;
    }
    cameraMode_ = profilePhase_ == 0 ? CameraMode::kOrbit : CameraMode::kFree;
    clock_.sunElevation = profilePhase_ == 2 ? -0.18f : 0.946f;
    if (cameraMode_ == CameraMode::kOrbit) return;

    // Ускоренный пролёт в метрах вдоль оси, с взглядом на 12 м вперёд.
    // Проверка рендера идёт независимо от симуляции автомобиля.
    const auto length = [](const auto& a, const auto& b) {
        return std::hypot(b.x - a.x, b.y - a.y);
    };
    float total = 0;
    for (size_t i = 1; i < route_.size(); ++i) total += length(route_[i - 1], route_[i]);
    const auto sample = [&](float distance) {
        for (size_t i = 1; i < route_.size(); ++i) {
            const auto a = route_[i - 1], b = route_[i];
            const float size = length(a, b);
            if (size > distance) {
                return DirectX::XMFLOAT2{std::lerp(a.x, b.x, distance / size),
                                         std::lerp(a.y, b.y, distance / size)};
            }
            distance -= size;
        }
        return route_.back();
    };
    const float t = std::clamp((phaseTime_ - kWarmup) / kDuration[profilePhase_], 0.0f, 1.0f);
    const float distance = (std::max)(0.0f, total - 1) * t;
    const auto p = sample(distance), q = sample(distance + 12);
    SetCityView({p.x, 2.31f, p.y}, std::atan2(q.x - p.x, q.y - p.y), -0.035f);
}

} // namespace game
