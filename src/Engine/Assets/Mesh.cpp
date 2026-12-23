#include "Mesh.h"

namespace dsim {

bool Mesh::Upload(ID3D11Device* device)
{
    // Пустой меш — ошибка программиста (фабрика/загрузчик обязана дать данные).
    if (vertices_.empty() || indices_.empty()) {
        return false;
    }

    if (!vertexBuffer_.Create(device, vertices_.data(),
                              vertices_.size() * sizeof(MeshVertex),
                              sizeof(MeshVertex))) {
        return false;
    }

    if (!indexBuffer_.Create(device, indices_.data(), indices_.size())) {
        return false;
    }

    return true;
}

} // namespace dsim