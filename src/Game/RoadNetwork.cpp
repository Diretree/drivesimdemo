#include "Game.h"
#include "RoadNetwork.h"
#include "Boulevard.h"
#include <Engine/Core/Log.h>

#include <algorithm>
#include <format>
#include <map>
#include <tuple>

namespace game {
using namespace DirectX;
using dsim::Surface;

namespace {
// Расстояние от точки до отрезка в плане.
float DistanceToSegment(XMFLOAT2 p, XMFLOAT2 a, XMFLOAT2 b)
{
    const float dx = b.x-a.x, dz = b.y-a.y, lengthSq = dx*dx + dz*dz;
    if (lengthSq == 0) return std::hypot(p.x-a.x, p.y-a.y);
    const float t = std::clamp(((p.x-a.x)*dx + (p.y-a.y)*dz) / lengthSq, 0.f, 1.f);
    return std::hypot(p.x-a.x-t*dx, p.y-a.y-t*dz);
}

bool NearOtherLine(XMFLOAT2 p, const std::vector<dsim::CityPolyline>& lines,
                   const dsim::CityPolyline* exclude, float extra)
{
    for (const auto& line : lines) {
        if (&line == exclude) continue;
        const float reach = line.width / 2 + extra;
        for (size_t i = 1; i < line.points.size(); ++i)
            if (DistanceToSegment(p, line.points[i-1], line.points[i]) < reach) return true;
    }
    return false;
}

float DistanceToRoute(XMFLOAT2 p, const std::vector<XMFLOAT2>& route)
{
    float distance = 1e6f;
    for (size_t i = 1; i < route.size(); ++i)
        distance = (std::min)(distance, DistanceToSegment(p, route[i-1], route[i]));
    return distance;
}

std::unique_ptr<dsim::Mesh> DrivewayProfile(const dsim::CityPolyline& road,
    const std::vector<dsim::CityPolyline>& roads, const dsim::CityBlock& block,
    const std::vector<XMFLOAT2>& route)
{
    constexpr float kStep = 0.5f, kEdge = 4.1f, kRamp = 3.f, kWidth = 5.5f;
    const auto rounded = dsim::MeshFactory::RoundCorners(road.points, 5.f);
    std::vector<XMFLOAT2> samples;
    if (rounded.size() < 2) return nullptr;
    const bool joinsBoulevard = DistanceToRoute(road.points.front(), route) < 5.f ||
                                DistanceToRoute(road.points.back(), route) < 5.f;
    samples.push_back(rounded.front());
    for (size_t i = 1; i < rounded.size(); ++i) {
        const auto a = rounded[i-1], b = rounded[i];
        const float length = std::hypot(b.x-a.x, b.y-a.y);
        const int count = (std::max)(1, static_cast<int>(std::ceil(length/kStep)));
        for (int j = 1; j <= count; ++j) {
            const float t = float(j)/count;
            samples.push_back({std::lerp(a.x,b.x,t), std::lerp(a.y,b.y,t)});
        }
    }
    auto mesh = std::make_unique<dsim::Mesh>();
    auto& vertices = mesh->GetVertices();
    auto& indices = mesh->GetIndices();
    const auto perpendicular = [&](size_t n) {
        const auto side = [&](size_t a, size_t b) {
            const float dx = samples[b].x-samples[a].x, dz = samples[b].y-samples[a].y;
            const float length = std::hypot(dx, dz);
            return length > 0.001f ? XMFLOAT2 {dz/length, -dx/length} : XMFLOAT2 {0, 0};
        };
        const auto a = side(n == 0 ? 0 : n-1, n == 0 ? 1 : n);
        const auto b = side(n+1 < samples.size() ? n : n-1, n+1 < samples.size() ? n+1 : n);
        const float divisor = 1 + a.x*b.x + a.y*b.y;
        return divisor < 0.5f ? a : XMFLOAT2 {(a.x+b.x)/divisor, (a.y+b.y)/divisor};
    };
    float station = 0;
    for (size_t i = 1; i < samples.size(); ++i) {
        auto a = samples[i-1], b = samples[i];
        const float length = std::hypot(b.x-a.x, b.y-a.y);
        if (length < 0.001f) continue;
        const float da = joinsBoulevard ? DistanceToRoute(a, route) : 1e6f;
        const float db = joinsBoulevard ? DistanceToRoute(b, route) : 1e6f;
        if (da < kEdge && db < kEdge) { station += length; continue; }
        float start = 0, end = 1;
        if (da < kEdge) start = std::clamp((kEdge-da)/(db-da), 0.f, 1.f);
        if (db < kEdge) end = std::clamp((da-kEdge)/(da-db), 0.f, 1.f);
        const auto sideA = perpendicular(i-1), sideB = perpendicular(i);
        bool openings[2][2] {};
        const float ends[] = {start, end};
        for (int row = 0; row < 2; ++row) {
            const float t = ends[row];
            const XMFLOAT2 p {std::lerp(a.x,b.x,t), std::lerp(a.y,b.y,t)};
            const XMFLOAT2 side {std::lerp(sideA.x,sideB.x,t), std::lerp(sideA.y,sideB.y,t)};
            for (int s = 0; s < 2; ++s) {
                const float offset = s ? kWidth/2 : -kWidth/2;
                const XMFLOAT2 edge {p.x+side.x*offset, p.y+side.y*offset};
                openings[row][s] = std::lerp(da,db,t) < kEdge+kRamp ||
                    NearOtherLine(edge, roads, &road, 1.5f) ||
                    NearOtherLine(edge, block.paths, nullptr, 1.f);
            }
        }
        // Асфальт и две фаски камня образуют одно поперечное сечение.
        for (int strip = 0; strip < 7; ++strip) {
            const float offsets[] = {-2.95f,-2.77f,-2.75f,-2.75f,2.75f,2.75f,2.77f,2.95f};
            const float heights[] = {0.08f,0.08f,0.06f,0,0,0.06f,0.08f,0.08f};
            const auto base = static_cast<uint32_t>(vertices.size());
            for (int row = 0; row < 2; ++row) {
                const float t = ends[row];
                const XMFLOAT2 p {std::lerp(a.x,b.x,t), std::lerp(a.y,b.y,t)};
                const float sideX = std::lerp(sideA.x, sideB.x, t);
                const float sideZ = std::lerp(sideA.y, sideB.y, t);
                const float distance = std::lerp(da,db,t);
                const float ramp = std::clamp((kEdge+kRamp-distance)/kRamp, 0.f, 1.f);
                for (int edge : {strip, strip+1}) {
                    float offset = offsets[edge];
                    const bool opening = openings[row][offset > 0 ? 1 : 0];
                    constexpr float kFlareRadius = 4.5f;
                    const float run = ramp * kRamp;
                    const float flare = kFlareRadius - std::sqrt(kFlareRadius*kFlareRadius - run*run);
                    offset += std::copysign(flare, offset);
                    const float y = kDrivewayY + 0.022f*ramp + (opening ? 0.f : heights[edge]);
                    dsim::MeshVertex v {};
                    v.position = {p.x+sideX*offset, y, p.y+sideZ*offset};
                    v.uv = {(station+t*length)/8, 0.5f+offset/(kWidth+2*flare)};
                    vertices.push_back(v);
                }
            }
            const auto diagonal = [&](uint32_t j, uint32_t k) {
                return XMVectorSubtract(XMLoadFloat3(&vertices[base+j].position),
                                        XMLoadFloat3(&vertices[base+k].position));
            };
            const auto cross = XMVector3Cross(diagonal(3,0), diagonal(1,2));
            if (XMVectorGetX(XMVector3LengthSq(cross)) < 1e-10f) {
                vertices.resize(base);
                continue;
            }
            const auto normal = XMVector3Normalize(cross);
            for (uint32_t j = 0; j < 4; ++j) XMStoreFloat3(&vertices[base+j].normal, normal);
            indices.insert(indices.end(), {base,base+3,base+1,base,base+2,base+3});
        }
        station += length;
    }
    return mesh;
}
} // namespace

std::vector<dsim::RoadAccess> BoulevardAccesses(const std::vector<XMFLOAT2>& route,
                                              const std::vector<dsim::CityPolyline>& roads)
{
    std::vector<dsim::RoadAccess> result(std::begin(kAccesses), std::end(kAccesses));
    for (const auto& road : roads) {
        if (road.lanes || road.points.size() < 2) continue;
        // По соседнему узлу определяем сторону въезда. У скруглённых углов
        // точка OSM может отстоять от новой оси на несколько метров.
        for (size_t end : {size_t(0), road.points.size() - 1}) {
            const auto p = road.points[end], q = road.points[end == 0 ? 1 : end-1];
            float along = 0, nearest = 5, station = 0;
            bool right = false;
            for (size_t i = 1; i < route.size(); ++i) {
                const auto a = route[i-1], b = route[i];
                const float dx = b.x-a.x, dz = b.y-a.y, len = std::hypot(dx, dz);
                if (len == 0) continue;
                const float t = std::clamp(((p.x-a.x)*dx + (p.y-a.y)*dz) / (len*len), 0.f, 1.f);
                const float distance = std::hypot(p.x-a.x-t*dx, p.y-a.y-t*dz);
                if (distance < nearest) {
                    nearest = distance;
                    station = along + t*len;
                    right = dz*(q.x-a.x) > dx*(q.y-a.y);
                }
                along += len;
            }
            if (nearest >= 5 || station < 1 || station > along-1) continue;
            // Дополнительные полтора метра с каждой стороны оставляют
            // место для поворота у пониженного бордюра.
            const float half = 5.5f / 2 + 1.5f;
            result.push_back({station-half, station+half, right, false, true});
        }
    }
    return result;
}

bool Game::BuildRoadNetwork(const dsim::CityBlock& block, const dsim::Mesh* box)
{
    if (block.roads.empty()) return true;
    streets_ = block.roads;
    boundary_ = block.boundary;
    // Собираем ленты одинакового профиля в один меш для GPU и PhysX.
    std::map<std::tuple<int, bool, float>, std::unique_ptr<dsim::Mesh>> groups;
    for (const auto& road : streets_) {
        if (road.passageWidth > 0) {
            const auto [center, size, yaw] = PassageTop(road);
            const auto world = XMMatrixScaling(size.x, size.y, size.z) * XMMatrixRotationY(yaw) *
                               XMMatrixTranslationFromVector(XMLoadFloat3(&center));
            renderObjects_.push_back({box, world, {Surface::kBrick, {0.52f, 0.085f, 0.038f, 1}}});
            if (simulation_ && !simulation_->AddObstacle(center, size, yaw)) return false;
        }
        auto ribbon = road.lanes ? dsim::MeshFactory::CreateRibbon(road.points, road.width, kStreetY) :
            DrivewayProfile(road, streets_, block, route_);
        if (!ribbon) return false;
        if (ribbon->GetIndexCount() == 0) continue;
        auto& mesh = groups[{road.lanes, road.oneWay, road.lanes ? road.width : 5.5f}];
        if (!mesh) mesh = std::make_unique<dsim::Mesh>();
        auto& vertices = mesh->GetVertices();
        const auto base = mesh->GetVertexCount();
        const auto& strip = ribbon->GetVertices();
        vertices.insert(vertices.end(), strip.begin(), strip.end());
        for (auto index : ribbon->GetIndices()) mesh->GetIndices().push_back(base + index);
    }
    for (auto& [profile, mesh] : groups) {
        const auto [lanes, oneWay, width] = profile;
        const auto* street = AddMesh(std::move(mesh));
        if (!street) return false;
        renderObjects_.push_back({street, XMMatrixIdentity(),
            {Surface::kStreet, {float(lanes), float(oneWay), width, 1}}});
        if (simulation_) {
            std::vector<XMFLOAT3> positions;
            positions.reserve(street->GetVertexCount());
            for (const auto& v : street->GetVertices()) positions.push_back(v.position);
            if (!simulation_->AddRoad(positions, street->GetIndices())) return false;
        }
    }

    constexpr XMFLOAT4 kSteel {0.19f, 0.21f, 0.23f, 1};
    constexpr XMFLOAT4 kBlack {0.019f, 0.023f, 0.025f, 1};
    constexpr XMFLOAT4 kWhite {0.82f, 0.82f, 0.77f, 1};
    for (const auto& s : block.signals) {
        const auto d = s.direction;
        const float yaw = std::atan2(d.x, d.y);
        const float x = s.point.x - d.x*s.setback, z = s.point.y - d.y*s.setback;
        const auto placement = XMMatrixRotationY(yaw) * XMMatrixTranslation(x, 0, z);
        const auto part = [&](XMFLOAT3 center, XMFLOAT3 size, XMFLOAT4 color, Surface type = Surface::kSolid) {
            const auto world = XMMatrixScaling(size.x, size.y, size.z) *
                XMMatrixTranslation(center.x, center.y, center.z) * placement;
            renderObjects_.push_back({box, world, {type, color}, 350});
        };
        const float laneWidth = s.oneWay ? s.width : s.width / 2;
        const float middle = (s.width - laneWidth) / 2;
        const float post = s.width / 2 + 0.8f;
        part({middle, kStreetY + 0.004f, -2}, {laneWidth - 0.25f, 0.006f, 0.42f}, kWhite);
        part({post, 3.45f, 0}, {0.16f, 6.9f, 0.16f}, kSteel);
        part({(post+middle)/2, 6.8f, 0}, {post-middle+0.18f, 0.14f, 0.14f}, kSteel);
        if (simulation_ && !simulation_->AddObstacle({x+d.y*post, 3.45f, z-d.x*post},
                                                     {0.16f, 6.9f, 0.16f}, yaw)) return false;
        for (float axis : {post, middle}) {
            const float y = axis == post ? 3.25f : 6.1f;
            part({axis, y, -0.15f}, {0.53f, 1.40f, 0.18f}, kWhite);
            part({axis, y, -0.26f}, {0.46f, 1.33f, 0.12f}, kBlack);
            // Альфа кодирует фазу и номер секции для SelectDetailLevels.
            const float phase = s.transverse ? 3.f : 0.f;
            const XMFLOAT4 lenses[] = {{1, 0.008f, 0.003f, phase}, {1, 0.48f, 0.01f, phase+1},
                                      {0.01f, 1, 0.18f, phase+2}};
            for (int i = 0; i < 3; ++i) {
                const float h = y + (1-i)*0.42f;
                part({axis, h, -0.335f}, {0.36f, 0.36f, 0.025f}, lenses[i], Surface::kSignal);
                part({axis, h+0.19f, -0.41f}, {0.40f, 0.035f, 0.21f}, kBlack);
            }
        }
    }
    // Непрерывный отбойник; коробки перекрываются в углах. У выездов
    // перед ним стоят красно-белые щиты на всю ширину проезжей части.
    for (size_t i = 0; i < boundary_.size(); ++i) {
        const auto a = boundary_[i], b = boundary_[(i+1) % boundary_.size()];
        const float dx = b.x-a.x, dz = b.y-a.y, length = std::hypot(dx, dz);
        const MapBarrier barrier(a, b);
        const auto world = XMMatrixRotationY(barrier.yaw) * XMMatrixTranslationFromVector(XMLoadFloat3(&barrier.center));
        renderObjects_.push_back({box, XMMatrixScaling(barrier.width, 1.1f, MapBarrier::kDepth)*world,
                                  {Surface::kSolid, kSteel}});
        if (simulation_ && !simulation_->AddObstacle(barrier.center, {barrier.width, 3, MapBarrier::kDepth},
                                                      barrier.yaw)) return false;
        for (const auto& road : streets_) {
            for (const auto p : {road.points.front(), road.points.back()}) {
                if (std::abs(dx*(p.y-a.y) - dz*(p.x-a.x)) > 0.1f*length) continue;
                const auto sign = XMMatrixScaling(road.width+3, 0.84f, 0.72f) *
                    XMMatrixRotationY(barrier.yaw) * XMMatrixTranslation(p.x, 0.85f, p.y);
                renderObjects_.push_back({box, sign, {Surface::kBarrier, kWhite}});
            }
        }
    }
    dsim::LogWrite(dsim::LogLevel::Info, std::format("Streets: {} ways, {} signal approaches, {} barriers",
        streets_.size(), block.signals.size(), boundary_.size()));
    return true;
}

} // namespace game
