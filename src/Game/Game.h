#pragma once

// Конкретное приложение симулятора.
// M2: меши сцены (куб/плоскость/сфера кодом + загрузка из .dsmesh),
// орбитальная и свободная камеры, depth buffer, wireframe (F3) и
// визуализация нормалей (F2). С M9 здесь появятся машина и физика.

#include <Engine/Assets/Mesh.h>
#include <Engine/Assets/Material.h>
#include <Engine/Core/App.h>
#include <Engine/Core/Input.h>
#include <Engine/Graphics/Buffers.h>
#include <Engine/Graphics/Device.h>
#include <Engine/Graphics/Shaders.h>
#include <Engine/Graphics/Texture.h>
#include <Engine/Scene/FreeCamera.h>
#include <Engine/Scene/OrbitCamera.h>

#include <DirectXMath.h>

#include <cstddef>
#include <memory>
#include <vector>

namespace game {

// Констант-блоки шейдеров. Раскладка в памяти обязана ТОЧНО совпадать
// с cbuffer в mesh.vert.hlsl: cbuffer всегда добивается до кратного 16 байт.
struct FrameConstants // b0 — обновляется раз в кадр
{
    DirectX::XMMATRIX viewProj;  // offset 0, 64 байта
    DirectX::XMFLOAT3 cameraPosition; // offset 64, 12 байт
    float debugMode;                  // offset 76: 0 — свет, 1 — нормали
};

struct ObjectConstants // b1 — обновляется для каждого объекта
{
    DirectX::XMMATRIX world;     // offset 0, 64 байта
    DirectX::XMFLOAT4 baseColor; // offset 64, 16 байт
    float specularStrength;      // offset 80, 4 байта
    float shininess;             // offset 84, 4 байта
    float padding[2];            // offset 88..95, выравнивание HLSL
};
static_assert(sizeof(FrameConstants) == 80);
static_assert(sizeof(ObjectConstants) == 96);
static_assert(offsetof(FrameConstants, cameraPosition) == 64);
static_assert(offsetof(FrameConstants, debugMode) == 76);
static_assert(offsetof(ObjectConstants, baseColor) == 64);
static_assert(offsetof(ObjectConstants, specularStrength) == 80);
static_assert(offsetof(ObjectConstants, shininess) == 84);

// Рендер-объект: меш + матрица мира + материал. Это минимальный «список сцены»:
// на один меш могут ссылаться несколько рендер-объектов (разные трансформации
// и материалы) — разделение «геометрия» (Mesh) и «экземпляр в сцене»
// (RenderObject). В M8 список превратится в инстансинг, в M9+ — в граф сцены.
struct RenderObject
{
    const dsim::Mesh* mesh = nullptr;
    DirectX::XMMATRIX world = DirectX::XMMatrixIdentity();
    dsim::Material material;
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
    // Создаёт устройство, шейдеры, input layout, констант-буферы,
    // состояния растеризатора.
    bool InitGraphics();

    // Строит сцену: земля, кубы, сфера, куб из файла .dsmesh.
    bool BuildScene();

    // Читает ввод и двигает активную камеру (F1 — режим, F2/F3 — отладка).
    void HandleCameraInput(float deltaTime);

    // Удобная трансформация: масштаб вокруг начала координат, затем перенос.
    static DirectX::XMMATRIX MakeWorld(const DirectX::XMFLOAT3& position,
                                       float uniformScale);

    // Папка с exe — от неё считаем пути к шейдерам и ассетам.
    static std::wstring ExeDirectory();

    dsim::gfx::Device device_;
    dsim::gfx::VertexShader vertexShader_;
    dsim::gfx::PixelShader pixelShader_;
    dsim::gfx::InputLayout inputLayout_;
    // Текстуры принадлежат Game и переживают материалы в renderObjects_.
    dsim::gfx::Texture checkerTexture_;
    dsim::gfx::Texture stripesTexture_;
    dsim::gfx::ConstantBuffer frameConstants_;  // b0: viewProj + debugMode
    dsim::gfx::ConstantBuffer objectConstants_; // b1: world + baseColor

    // Два состояния растеризатора: залитое (с отбраковкой задних граней)
    // и wireframe. Переключение — F3.
    dsim::ComPtr<ID3D11RasterizerState> rasterizerSolid_;
    dsim::ComPtr<ID3D11RasterizerState> rasterizerWireframe_;

    dsim::Input input_;
    dsim::OrbitCamera orbitCamera_;
    dsim::FreeCamera freeCamera_;
    bool freeCameraActive_ = false;

    // Меши храним как unique_ptr: Mesh не копируется (внутри ComPtr),
    // но перемещается — vector<unique_ptr> безопасный контейнер.
    // Владение здесь, рендер-объекты ссылаются на меши указателями.
    std::vector<std::unique_ptr<dsim::Mesh>> meshes_;
    std::vector<RenderObject> renderObjects_;

    bool wireframe_ = false;
    bool debugNormals_ = false;
    bool screenshotRequested_ = false; // тестовый флаг --screenshot (см. OnInit)

    // Счётчики FPS: заголовок обновляем раз в 0.5 секунды.
    float fpsTimer_ = 0.0f;
    uint32_t frameCounter_ = 0;
};

} // namespace game
