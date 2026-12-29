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

struct OcclusionBuffer
{
    static constexpr int kWidth = 128, kHeight = 72;
    float depth[kHeight][kWidth];

    void Clear()
    {
        for (auto& row : depth) std::fill_n(row, kWidth, 1.f);
    }

    void Rasterize(DirectX::XMFLOAT2 a, DirectX::XMFLOAT2 b, float top,
                   const DirectX::XMMATRIX& viewProj)
    {
        using namespace DirectX;
        const auto clip = [&](XMFLOAT2 p, float y) {
            return XMVector4Transform(XMVectorSet(p.x, y, p.y, 1), viewProj);
        };
        const XMVECTOR quad[] = {clip(a, 0), clip(b, 0), clip(b, top), clip(a, top)};
        // Обрезаем стену по z >= 0 до деления на w: у длинной стены один
        // торец часто за камерой. После среза остаётся до пяти вершин.
        XMFLOAT2 points[6];
        int count = 0;
        float farZ = 0, bottom = kHeight, upper = 0;
        const auto project = [&](XMVECTOR v) {
            if (XMVectorGetW(v) <= 0) return false;
            const auto ndc = XMVectorDivide(v, XMVectorSplatW(v));
            const float y = (XMVectorGetY(ndc) + 1) * (kHeight / 2);
            points[count++] = {(XMVectorGetX(ndc) + 1) * (kWidth / 2), y};
            bottom = (std::min)(bottom, y);
            upper = (std::max)(upper, y);
            farZ = (std::max)(farZ, XMVectorGetZ(ndc));
            return true;
        };
        auto prev = quad[3];
        for (auto v : quad) {
            const float z0 = XMVectorGetZ(prev), z1 = XMVectorGetZ(v);
            if ((z0 < 0) != (z1 < 0) && !project(XMVectorLerp(prev, v, z0 / (z0 - z1)))) return;
            if (z1 >= 0 && !project(v)) return;
            prev = v;
        }
        if (count < 3 || farZ >= 1 || upper <= bottom) return;

        // Для выпуклой стены достаточно пересечь интервалы на обеих границах
        // строки. Округление внутрь оставляет только полностью закрытые ячейки.
        float lastLeft = kWidth, lastRight = 0;
        const int firstRow = static_cast<int>(std::ceil((std::max)(0.f, bottom)));
        for (int y = firstRow; y <= kHeight && y <= upper; ++y) {
            float left = kWidth, right = 0;
            auto p = points[count - 1];
            for (int i = 0; i < count; ++i) {
                const auto q = points[i];
                if ((p.y <= y && y < q.y) || (q.y <= y && y < p.y)) {
                    const float x = std::lerp(p.x, q.x, (y - p.y) / (q.y - p.y));
                    left = (std::min)(left, x);
                    right = (std::max)(right, x);
                }
                p = q;
            }
            if (y > firstRow) {
                const int begin = static_cast<int>(std::ceil((std::max)({0.f, left, lastLeft})));
                const float end = (std::min)({float(kWidth), right, lastRight});
                // Дальняя точка стены даёт верхнюю оценку глубины любой её ячейки.
                for (int x = begin; x + 1 <= end; ++x)
                    depth[y-1][x] = (std::min)(depth[y-1][x], farZ);
            }
            lastLeft = left;
            lastRight = right;
        }
    }

    bool Hidden(const DirectX::BoundingBox& box, const DirectX::XMMATRIX& viewProj) const
    {
        using namespace DirectX;
        XMFLOAT3 corners[8];
        box.GetCorners(corners);
        auto lo = XMVectorReplicate(1.f), hi = XMVectorReplicate(-1.f);
        for (const auto& corner : corners) {
            const auto clip = XMVector3Transform(XMLoadFloat3(&corner), viewProj);
            if (XMVectorGetZ(clip) <= 0 || XMVectorGetW(clip) <= 0) return false;
            const auto ndc = XMVectorDivide(clip, XMVectorSplatW(clip));
            lo = XMVectorMin(lo, ndc);
            hi = XMVectorMax(hi, ndc);
        }
        constexpr float kDepthBias = 0.000002f;
        const float nearZ = XMVectorGetZ(lo) - kDepthBias;
        lo = XMVectorMax(lo, XMVectorReplicate(-1.f));
        hi = XMVectorMin(hi, XMVectorReplicate(1.f));
        const int x0 = int((XMVectorGetX(lo) + 1) * (kWidth / 2));
        const int y0 = int((XMVectorGetY(lo) + 1) * (kHeight / 2));
        const int x1 = (std::min)(kWidth-1, int((XMVectorGetX(hi) + 1) * (kWidth / 2)));
        const int y1 = (std::min)(kHeight-1, int((XMVectorGetY(hi) + 1) * (kHeight / 2)));
        if (x0 > x1 || y0 > y1) return false;
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                if (depth[y][x] >= nearZ) return false;
        return true;
    }
};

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
    // После сортировки экземпляры одного меша идут подряд. Границы деревьев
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
            object.bounds.Extents.y += 0.05f;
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
        if (m.surface == dsim::Surface::kSprig || m.surface == dsim::Surface::kBark ||
            m.surface == dsim::Surface::kBirch) object.instance.surface.w = 0;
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
            auto& bounds = detailGroups_.back().bounds;
            BoundingBox::CreateMerged(bounds, bounds, object.bounds);
        } else {
            detailGroups_.push_back({&object, 1, object.bounds});
        }
        object.detailGroup = static_cast<uint32_t>(detailGroups_.size() - 1);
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
    sceneEye_ = eye;
    for (const auto& group : detailGroups_) {
        const auto first = group.first;
        const auto count = group.count;
        const float range = first->maxDistance;
        const float distanceSq = culling_ ? DistanceSquared(first->lodBounds, eye) : 0;
        if (range < 0 || distanceSq > range * range) continue;
        float treeFade = 0;
        if (first->treeLevel != RenderObject::TreeLevel::kNone) {
            constexpr float kNearStart = 85.f, kNearEnd = 115.f;
            constexpr float kFarStart = 210.f, kFarEnd = 240.f;
            const float distance = std::sqrt(distanceSq);
            const bool nearTree = first->treeLevel == RenderObject::TreeLevel::kNear;
            if (nearTree ? distance >= kNearEnd : distance <= kNearStart) continue;
            // Знак отличает входящий LOD2 от уходящей геометрии.
            if (distance < kNearEnd) {
                const float t = std::clamp((distance-kNearStart)/(kNearEnd-kNearStart), 0.f, 1.f);
                treeFade = nearTree ? t : -t;
            } else if (treeImpostors_) {
                treeFade = std::clamp((distance-kFarStart)/(kFarEnd-kFarStart), 0.f, 1.f);
            }
        }
        // Последняя четверть дистанции: плавно уменьшаем высоту травы,
        // покрытие листвы или глубину выступов на фасаде.
        const float fade = range > 0 && distanceSq > 0.5625f * range * range
            ? std::clamp(4.f * std::sqrt(distanceSq) / range - 3.f, 0.f, 1.f) : 0.f;
        const float inset = fade * fade * (3 - 2 * fade);
        for (size_t i = 0; i < count; ++i) {
            auto& object = first[i];
            if (object.treeLevel != RenderObject::TreeLevel::kNone)
                object.instance.surface.w = treeFade;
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
                         bool capture, bool coarseShadow, const DirectX::XMFLOAT3* spotPosition)
{
    const Frustum frustum(viewProj);
    OcclusionBuffer buffer;
    size_t wallCount = 0;
    if (occlusion_ && !shadow && !capture) {
        constexpr size_t kMaxWalls = 48;
        struct Candidate { float distanceSq; const OcclusionWall* wall; };
        Candidate nearest[kMaxWalls];
        for (const auto& wall : walls_) {
            const auto a = wall.a, b = wall.b;
            const float dx = b.x - a.x, dz = b.y - a.y;
            const float ex = sceneEye_.x - a.x, ez = sceneEye_.z - a.y;
            if (dx * ez >= dz * ex || frustum.Outside(wall.bounds)) continue;
            const float t = std::clamp((ex*dx + ez*dz) / (dx*dx + dz*dz), 0.f, 1.f);
            const float dy = sceneEye_.y - std::clamp(sceneEye_.y, 0.f, wall.top);
            const float d = (ex-t*dx)*(ex-t*dx) + (ez-t*dz)*(ez-t*dz) + dy*dy;
            if (wallCount == kMaxWalls && d >= nearest[kMaxWalls-1].distanceSq) continue;
            if (wallCount < kMaxWalls) ++wallCount;
            size_t i = wallCount - 1;
            for (; i && nearest[i-1].distanceSq > d; --i) nearest[i] = nearest[i-1];
            nearest[i] = {d, &wall};
        }
        buffer.Clear();
        for (size_t i = 0; i < wallCount; ++i) {
            const auto& wall = *nearest[i].wall;
            buffer.Rasterize(wall.a, wall.b, wall.top, viewProj);
        }
    }
    uint32_t lastGroup = UINT_MAX;
    bool hidden = false;
    visible_.clear();
    impostors_.clear();
    const bool useTrees = treeImpostors_ && !capture && !spotPosition && (!shadow || coarseShadow);
    for (const auto* object : nearby_) {
        if (capture && object->carNode >= 0) continue;
        if (coarseShadow && object->facadeDepthRatio > 0) continue;
        const auto type = object->material.surface;
        // В дальних CSM у LOD1 уже есть shadowLod, в захвате нет дизеринга.
        if ((coarseShadow || capture) && object->treeLevel == RenderObject::TreeLevel::kFar &&
            object->instance.surface.w < 0) continue;
        const float fade = useTrees && object->treeLevel == RenderObject::TreeLevel::kFar
            ? object->instance.surface.w : 0.f;
        if (fade >= 1 && type != dsim::Surface::kSprig) continue;
        // Тонкие травинки меньше текселя карты теней, тень даёт основной слой.
        if (shadow && type == dsim::Surface::kBlade &&
            (coarseShadow || object->maxDistance == kFineGrassRange)) continue;
        if (shadow && (type == dsim::Surface::kGrass || type == dsim::Surface::kPaving ||
                       type == dsim::Surface::kRoad || type == dsim::Surface::kStreet ||
                       type == dsim::Surface::kSkid)) {
            continue;
        }
        const auto& bounds = object->carNode >= 0 ? object->lodBounds : object->bounds;
        constexpr float kRadius = dsim::SpotShadowPass::kRadius;
        if ((spotPosition && DistanceSquared(bounds, *spotPosition) > kRadius * kRadius) ||
            ((culling_ || spotPosition) && frustum.Outside(bounds))) {
            ++stats.outside;
            continue;
        }
        if (wallCount && object->carNode < 0 && type != dsim::Surface::kSkid) {
            // Сортировка сохраняется после LOD и фрустума: один тест на группу.
            if (lastGroup != object->detailGroup) {
                lastGroup = object->detailGroup;
                const auto& box = detailGroups_[lastGroup].bounds;
                constexpr float kSafeDistance = 3.f;
                hidden = DistanceSquared(box, sceneEye_) > kSafeDistance*kSafeDistance &&
                         buffer.Hidden(box, viewProj);
                if (hidden) ++stats.occludedGroups;
            }
            if (hidden) {
                ++stats.occludedInstances;
                continue;
            }
        }
        if (fade > 0 && type == dsim::Surface::kSprig) impostors_.push_back(object);
        if (fade < 1) visible_.push_back(object);
    }
    if (visible_.empty() && impostors_.empty()) return;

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
        if ((!useTrees && object->treeLevel == RenderObject::TreeLevel::kFar && data.surface.w > 0) ||
            ((coarseShadow || capture) && object->treeLevel == RenderObject::TreeLevel::kNear)) {
            const DirectX::XMFLOAT4 surface {data.surface.x, data.surface.y, data.surface.z, 0};
            std::memcpy(dest + offsetof(InstanceData, surface), &surface, sizeof(surface));
        }
        std::memcpy(dest + kPrevOffset, &prevWorld, sizeof(prevWorld));
        dest += sizeof(InstanceData);
    }
    for (const auto* tree : impostors_) {
        auto data = tree->instance;
        data.baseColor.w = data.surface.w;
        data.surface = treeFrames_[tree->treeFrame];
        std::memcpy(dest, &data, sizeof(data));
        dest += sizeof(data);
    }
    context->Unmap(instanceBuffer_.Get(), 0);

    // В каскадах 45–220 и 220–1250 м мелкие ветви меньше текселя.
    // У LOD2 те же текстуры, корень и матрица ветра, что и у LOD1.
    const auto passMesh = [coarseShadow](const RenderObject* o) {
        return coarseShadow && o->shadowLod ? o->shadowLod : o->mesh;
    };
    if (!shadow) {
        auto* detail = sprigDetail_.View();
        context->PSSetShaderResources(102, 1, &detail);
    }
    for (UINT first = 0; first < visible_.size();) {
        const auto* mesh = passMesh(visible_[first]);
        const auto* texture = visible_[first]->material.albedoTexture;
        UINT end = first + 1;
        while (end < visible_.size() && passMesh(visible_[end]) == mesh &&
               visible_[end]->material.albedoTexture == texture) {
            ++end;
        }
        const auto surface = visible_[first]->material.surface;
        const bool cutout = surface == dsim::Surface::kSprig ||
            surface == dsim::Surface::kBark || surface == dsim::Surface::kBirch;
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
    if (impostors_.empty()) return;
    ID3D11ShaderResourceView* views[] = {treeColor_.Get(), treeNormal_.Get()};
    auto* sampler = treeSampler_.Get();
    // Сохраняем привязки CSM (t1), грунта (t12–23) и атмосферы (от t24).
    constexpr UINT kTreeSlot = 100;
    context->PSSetShaderResources(kTreeSlot, 2, views);
    context->PSSetSamplers(0, 1, &sampler);
    context->VSSetShader(impostorVertex_.Get(), nullptr, 0);
    context->PSSetShader(shadow ? impostorShadow_.Get() : impostorPixel_.Get(), nullptr, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11Buffer* buffers[] = {nullptr, instanceBuffer_.Get()};
    constexpr UINT kStrides[] = {0, sizeof(InstanceData)}, kOffsets[] = {0, 0};
    context->IASetVertexBuffers(0, 2, buffers, kStrides, kOffsets);
    const UINT count = static_cast<UINT>(impostors_.size());
    context->DrawInstanced(4, count, 0, static_cast<UINT>(visible_.size()));
    ++stats.draws;
    stats.instances += count;
    stats.vertices += 4 * count;
    stats.impostors += count;
    ID3D11ShaderResourceView* empty[2] {};
    context->PSSetShaderResources(kTreeSlot, 2, empty);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadow ? shadowVertexShader_.Get() : vertexShader_.Get(), nullptr, 0);
    context->PSSetShader(shadow ? nullptr : pixelShader_.Get(), nullptr, 0);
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
        profileSceneDraws_ += sceneStats_.draws;
        profileOccludedGroups_ += sceneStats_.occludedGroups;
        profileOccludedInstances_ += sceneStats_.occludedInstances;
        profileVertices_ += sceneStats_.vertices + shadowStats_.vertices;
        profileShadowVertices_ += shadowStats_.vertices;
    }
    phaseTime_ += deltaTime;
    measureFrame_ = phaseTime_ >= kWarmup;
    const float duration = (profileTrees_ || profileSchool_ || profileView_) ? 8.f : profileDrive_ ? 10.f : kDuration[profilePhase_];
    if (phaseTime_ >= kWarmup + duration && !frameTimes_.empty()) {
        const auto count = frameTimes_.size();
        const double seconds = std::accumulate(frameTimes_.begin(), frameTimes_.end(), 0.0);
        std::sort(frameTimes_.begin(), frameTimes_.end());
        const auto percentile = [&](size_t p) { return frameTimes_[(count - 1) * p / 100] * 1000; };
        // Записываем фактическую высоту солнца: profile-city меняет её напрямую,
        // поэтому только показание часов не описывает освещение каждой фазы.
        dsim::LogWrite(dsim::LogLevel::Info, std::format(
            "Profile conditions: sun height {:.3f}, rain {:.3f}, wetness {:.3f}, clouds {}, "
            "shadows {}, stabilized {}, full shadow geometry {}, SSAO {}, bloom {}, FXAA {}, PBR {}, VSync {}, TAA {}",
            clock_.sunElevation, weather_.Rain(), weather_.wetness, cloudsEnabled_,
            shadowsEnabled_, stableShadows_, fullShadowGeometry_, ssaoEnabled_, bloomEnabled_,
            fxaaEnabled_ && !(taaEnabled_ && !debugShadow_ && !debugNormals_ && !debugGeometry_), usePbr_,
            device_.VSyncEnabled(), taaEnabled_));
        dsim::LogWrite(dsim::LogLevel::Info, std::format(
            "Profile {}: {}x{}, {} frames, {:.1f} FPS, p95 {:.2f} ms, p99 {:.2f} ms, avg {} draws / {} vertices ({} scene + {} shadows)",
            profileView_ ? "view" : profileSchool_ ? "school" : profileTrees_ ? "trees" : profileDrive_ ? "drive" : kNames[profilePhase_],
            device_.Width(), device_.Height(), count,
            static_cast<double>(count) / seconds, percentile(95), percentile(99), profileDraws_ / count,
            profileVertices_ / count, (profileVertices_ - profileShadowVertices_) / count,
            profileShadowVertices_ / count));
        dsim::LogWrite(dsim::LogLevel::Info, std::format(
            "Profile scene: {} draws, occlusion {}, {} groups / {} instances culled",
            profileSceneDraws_ / count, occlusion_, profileOccludedGroups_ / count, profileOccludedInstances_ / count));
        measureFrame_ = false;
        dsim::LogWrite(dsim::LogLevel::Info, std::format("Tree impostors (last frame): scene {}, CSM {}",
            sceneStats_.impostors, shadowStats_.impostors));
        profiler_.Report();
        if (profileView_ || profileSchool_ || profileTrees_ || profileDrive_ || ++profilePhase_ == std::size(kDuration)) {
            profiling_ = false;
            PostMessageW(MainWindow().Handle(), WM_CLOSE, 0, 0);
            return;
        }
        phaseTime_ = 0;
        frameTimes_.clear();
        profileDraws_ = profileVertices_ = profileShadowVertices_ = 0;
        profileSceneDraws_ = profileOccludedGroups_ = profileOccludedInstances_ = 0;
    }
    if (profileDrive_ || profileSchool_ || profileView_) return;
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
