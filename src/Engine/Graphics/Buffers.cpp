#include "Buffers.h"

#include <Engine/Core/HrCheck.h>

#include <cstring>

namespace dsim::gfx {

bool VertexBuffer::Create(ID3D11Device* device, const void* data, size_t byteSize,
                          uint32_t stride)
{
    D3D11_BUFFER_DESC desc {};
    desc.ByteWidth = static_cast<UINT>(byteSize);
    desc.Usage = D3D11_USAGE_DEFAULT;             // GPU читает, CPU не трогает после создания
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.CPUAccessFlags = 0;

    D3D11_SUBRESOURCE_DATA initData {};
    initData.pSysMem = data;
    initData.SysMemPitch = stride;

    ID3D11Buffer* rawBuffer = nullptr;
    DSIM_REQUIRE(device->CreateBuffer(&desc, &initData, &rawBuffer));
    buffer_.Attach(rawBuffer);
    return true;
}

bool IndexBuffer::Create(ID3D11Device* device, const uint32_t* indices, size_t indexCount)
{
    D3D11_BUFFER_DESC desc {};
    desc.ByteWidth = static_cast<UINT>(indexCount * sizeof(uint32_t));
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_INDEX_BUFFER;

    D3D11_SUBRESOURCE_DATA initData {};
    initData.pSysMem = indices;

    ID3D11Buffer* rawBuffer = nullptr;
    DSIM_REQUIRE(device->CreateBuffer(&desc, &initData, &rawBuffer));
    buffer_.Attach(rawBuffer);
    return true;
}

bool ConstantBuffer::Create(ID3D11Device* device, ID3D11DeviceContext* context,
                            size_t byteSize)
{
    D3D11_BUFFER_DESC desc {};
    desc.ByteWidth = static_cast<UINT>(byteSize);
    desc.Usage = D3D11_USAGE_DYNAMIC;             // CPU пишет, GPU читает
    desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    ID3D11Buffer* rawBuffer = nullptr;
    DSIM_REQUIRE(device->CreateBuffer(&desc, /*pInitialData=*/nullptr, &rawBuffer));
    buffer_.Attach(rawBuffer);
    // Указатель заимствован у Device: собственной COM-ссылки у нас ещё нет.
    // Конструктор ComPtr делает AddRef; Attach здесь привёл бы к лишнему Release.
    context_ = ComPtr<ID3D11DeviceContext>(context);
    return true;
}

void ConstantBuffer::Update(const void* data, size_t byteSize)
{
    // Map возвращает структуру с pData — указателем на отображённую память.
    // Копировать нужно именно в pData (старая версия копировала в nullptr —
    // мгновенный access violation при первом же кадре).
    D3D11_MAPPED_SUBRESOURCE mapped {};

    // DISCARD: старое содержимое не нужно — GPU может переиспользовать буфер,
    // это самый быстрый режим для покадрового обновления.
    DSIM_REQUIRE(context_->Map(buffer_.Get(), /*SubResource=*/0, D3D11_MAP_WRITE_DISCARD,
                               /*MapFlags=*/0, &mapped));
    std::memcpy(mapped.pData, data, byteSize);
    context_->Unmap(buffer_.Get(), /*SubResource=*/0);
}

} // namespace dsim::gfx
