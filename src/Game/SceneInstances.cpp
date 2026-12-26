#include "Game.h"

#include <Engine/Core/HrCheck.h>
#include <Engine/Core/Log.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

namespace game {
namespace {

// В DX11 видимый объём задан неравенствами -w <= x,y <= w и 0 <= z <= w.
// При умножении строки на матрицу каждая координата — скалярное произведение
// со столбцом. Складывая столбцы, получаем плоскости в мировых координатах.
struct Frustum
{
    DirectX::XMVECTOR planes[6];

    explicit Frustum(const DirectX::XMMATRIX& viewProj)
    {
        using namespace DirectX;
        const auto m = XMMatrixTranspose(viewProj);
        planes[0] = m.r[3] + m.r[0];
        planes[1] = m.r[3] - m.r[0];
        planes[2] = m.r[3] + m.r[1];
        planes[3] = m.r[3] - m.r[1];
        planes[4] = m.r[2];
        planes[5] = m.r[3] - m.r[2];
        for (auto& plane : planes) plane = XMPlaneNormalize(plane);
    }

    bool Outside(const DirectX::BoundingBox& box) const
    {
        for (const auto& plane : planes) {
            if (box.Intersects(plane) == DirectX::BACK) return true;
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
    // Сортируем один раз: отбор видимых объектов сохраняет порядок групп.
    std::sort(renderObjects_.begin(), renderObjects_.end(), [](const auto& a, const auto& b) {
        if (a.mesh != b.mesh) return std::less<>{}(a.mesh, b.mesh);
        return std::less<>{}(a.material.albedoTexture, b.material.albedoTexture);
    });
    for (auto& object : renderObjects_) {
        const float determinant = XMVectorGetX(XMMatrixDeterminant(object.world));
        if (determinant == 0.0f || !std::isfinite(determinant)) {
            dsim::LogWrite(dsim::LogLevel::Error, "Scene: invalid world transform");
            return false;
        }
        const auto& vertices = object.mesh->GetVertices();
        BoundingBox local;
        BoundingBox::CreateFromPoints(local, vertices.size(), &vertices.front().position,
                                      sizeof(dsim::MeshVertex));
        local.Transform(object.bounds, object.world);
        if (object.lodBounds.Extents.y == 0) object.lodBounds = object.bounds;
        const auto& m = object.material;
        object.instance = {
            object.world, XMMatrixTranspose(XMMatrixInverse(nullptr, object.world)), m.baseColor,
            { m.pbr.metallic, m.pbr.roughness, m.specularStrength, m.shininess },
            { static_cast<float>(m.surface), XMMatrixIsIdentity(object.world) ? 0.0f : 1.0f, 0, 0 }
        };
    }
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

void Game::DrawInstances(const DirectX::XMMATRIX& viewProj, const DirectX::XMFLOAT3& eye,
                         bool shadow, DrawStats& stats)
{
    // Плоскости берём из текущего прохода, расстояние всегда считаем от камеры.
    const Frustum frustum(viewProj);
    visible_.clear();
    for (const auto& object : renderObjects_) {
        const auto type = object.material.surface;
        if (shadow && (type == dsim::Surface::kGrass || type == dsim::Surface::kPaving ||
                       type == dsim::Surface::kRoad)) {
            continue;
        }
        if (culling_ && DistanceSquared(object.lodBounds, eye) > object.maxDistance * object.maxDistance) {
            ++stats.distant;
            continue;
        }
        if (culling_ && frustum.Outside(object.bounds)) {
            ++stats.outside;
            continue;
        }
        visible_.push_back(&object);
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
        std::memcpy(dest, &object->instance, sizeof(InstanceData));
        dest += sizeof(InstanceData);
    }
    context->Unmap(instanceBuffer_.Get(), 0);

    for (UINT first = 0; first < visible_.size();) {
        const auto* mesh = visible_[first]->mesh;
        const auto* texture = visible_[first]->material.albedoTexture;
        UINT end = first + 1;
        while (end < visible_.size() && visible_[end]->mesh == mesh &&
               visible_[end]->material.albedoTexture == texture) {
            ++end;
        }
        if (!shadow && texture) {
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
        ++stats.draws;
        stats.instances += count;
        stats.vertices += mesh->GetVertexCount() * count;
        first = end;
    }
}

} // namespace game
