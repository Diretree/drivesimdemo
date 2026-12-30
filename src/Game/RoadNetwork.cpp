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
            const float half = road.width / 2 + 1.5f;
            result.push_back({station-half, station+half, right, false});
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
        auto ribbon = dsim::MeshFactory::CreateRibbon(road.points, road.width, road.lanes ? kStreetY : kDrivewayY);
        if (!ribbon) return false;
        auto& mesh = groups[{road.lanes, road.oneWay, road.width}];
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

    // У дворовых проездов край ленты ограничен низким бордюром.
    // Разрывы определяются по пересечениям с другими дорогами и дорожками.
    constexpr float kCurbWidth = 0.18f, kCurbHeight = 0.12f, kSample = 1.5f;
    constexpr XMFLOAT4 kCurbColor {0.52f, 0.51f, 0.47f, 1};
    for (const auto& road : streets_) {
        if (road.lanes || road.passageWidth > 0) continue;
        for (size_t i = 1; i < road.points.size(); ++i) {
            const auto a = road.points[i-1], b = road.points[i];
            const float dx = b.x-a.x, dz = b.y-a.y, length = std::hypot(dx, dz);
            if (length < 0.1f) continue;
            const float tx = dx/length, tz = dz/length, yaw = std::atan2(tx, tz);
            const int count = (std::max)(1, int(std::ceil(length/kSample)));
            const float step = length/count;
            for (float side : {-1.f, 1.f}) {
                const float offset = side * (road.width/2 + kCurbWidth/2);
                const auto point = [&](float t) {
                    return XMFLOAT2 {a.x+tx*t+tz*offset, a.y+tz*t-tx*offset};
                };
                const auto open = [&](XMFLOAT2 p) {
                    return NearOtherLine(p, streets_, &road, 0.9f) ||
                           NearOtherLine(p, block.paths, nullptr, 1.8f) ||
                           NearOtherLine(p, block.boulevards, nullptr, 5.2f);
                };
                float begin = -1;
                for (int j = 0; j <= count; ++j) {
                    const bool clear = j < count && !open(point((j+0.5f)*step));
                    if (clear && begin < 0) begin = j*step;
                    if (clear || begin < 0) continue;
                    const float end = j*step, span = end-begin;
                    const auto center = point((begin+end)/2);
                    const XMFLOAT3 position {center.x, kDrivewayY+kCurbHeight/2, center.y};
                    const XMFLOAT3 size {kCurbWidth, kCurbHeight, span};
                    const auto world = XMMatrixScaling(size.x, size.y, size.z) *
                        XMMatrixRotationY(yaw) * XMMatrixTranslationFromVector(XMLoadFloat3(&position));
                    renderObjects_.push_back({box, world, {Surface::kSolid, kCurbColor}, 350});
                    if (simulation_ && !simulation_->AddObstacle(position, size, yaw)) return false;
                    begin = -1;
                }
            }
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
