#pragma once

// Конкретное приложение симулятора.
// M1: первый треугольник на DirectX 11 — вершинный/пиксельный шейдеры,
// vertex/index/constant buffers, swap chain, обработка resize.
// С M2 здесь появится камера и меши, с M9 — машина и физика.

#include <Engine/Core/App.h>
#include <Engine/Graphics/Buffers.h>
#include <Engine/Graphics/Device.h>
#include <Engine/Graphics/Shaders.h>

#include <DirectXMath.h>

namespace game {

// Вершина треугольника — должна совпадать с VertexInput в triangle.vert.hlsl
// и с D3D11_INPUT_ELEMENT_DESC в InitGraphics().
//
// ВАЖНО: позиция — float4 (16 байт), а не float3! Шейдер объявляет
// `float4 position : SV_Position`, и input layout обязан дать ровно
// float4-размер (R32G32B32A32_FLOAT). Несовпадение = DrawIndexed молча
// не рисует ничего. w = 1.0 — стандартная clip-space координата точки.
struct Vertex
{
    DirectX::XMFLOAT4 position; // 16 байт (x, y, z, w=1)
    DirectX::XMFLOAT3 color;    // 12 байт (итого stride = 28, выравнивание 4)
};

class Game : public dsim::App
{
protected:
    bool OnInit() override;
    void OnUpdate(float deltaTime) override;
    void OnRender() override;
    void OnShutdown() override;
    void OnResize(uint32_t width, uint32_t height) override;

private:
    // Создаёт устройство, шейдеры, буферы и input layout.
    bool InitGraphics();

    // Папка с exe — от неё считаем путь к скомпилированным шейдерам.
    static std::wstring ExeDirectory();

    dsim::gfx::Device device_;
    dsim::gfx::VertexShader vertexShader_;
    dsim::gfx::PixelShader pixelShader_;
    dsim::gfx::InputLayout inputLayout_;
    dsim::gfx::VertexBuffer vertexBuffer_;
    dsim::gfx::IndexBuffer indexBuffer_;
    dsim::gfx::ConstantBuffer frameConstants_; // MVP-матрица, обновляется каждый кадр
    dsim::ComPtr<ID3D11RasterizerState> rasterizerState_; // явное состояние растеризатора

    float rotation_ = 0.0f; // угол вращения треугольника (демо constant buffer'а)

    // Счётчики FPS: заголовок обновляем раз в 0.5 секунды.
    float fpsTimer_ = 0.0f;
    uint32_t frameCounter_ = 0;
};

} // namespace game