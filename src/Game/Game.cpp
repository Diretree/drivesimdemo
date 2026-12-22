#include "Game.h"

#include <Engine/Core/HrCheck.h>
#include <Engine/Core/Log.h>

#include <format>

namespace game {

bool Game::OnInit()
{
    dsim::LogWrite(dsim::LogLevel::Info,
                   "Game initialized (M1: DX11 triangle)");

    return InitGraphics();
}

bool Game::InitGraphics()
{
    // --- 1. Устройство + swap chain ---
    dsim::gfx::DeviceConfig deviceConfig {};
    deviceConfig.window = MainWindow().Handle();
    deviceConfig.vsync = true;
    // width/height = 0 -> Device сам возьмёт клиентскую область окна.
    if (!device_.Init(deviceConfig)) {
        return false;
    }

    // --- 2. Шейдеры (компилируются fxc-ом на этапе сборки, см. CMakeLists) ---
    const std::wstring shaderDir = ExeDirectory() + L"shaders";
    if (!vertexShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\triangle.vert.cso")) {
        return false;
    }
    if (!pixelShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\triangle.frag.cso")) {
        return false;
    }

    // --- 3. Input layout: связка C++-структуры Vertex и семантик шейдера ---
    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        // SemanticName/SemanticIndex должны совпадать с HLSL (SV_Position, COLOR).
        // Форматы — ровно те же, что в шейдере: float4 позиция, float3 цвет.
        { "SV_Position", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0,
          D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 16,
          D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    if (!inputLayout_.Create(device_.D3DDevice(), elements, ARRAYSIZE(elements),
                             vertexShader_.Bytecode(), vertexShader_.BytecodeSize())) {
        return false;
    }

    // --- 4. Геометрия треугольника ---
    // Координаты уже в клип-пространстве (-1..1 по x/y), поэтому MVP
    // пока равен единичной матрице (точнее — матрице вращения вокруг Z).
    // w = 1.0 — обязательное условие для корректной перспективы.
    static const Vertex vertices[] = {
        { { -0.6f, -0.5f, 0.0f, 1.0f }, { 1.0f, 0.0f, 0.0f } }, // низ-лево: красный
        { { 0.6f, -0.5f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f } },  // низ-право: зелёный
        { { 0.0f, 0.6f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f } },   // верх: синий
    };
    if (!vertexBuffer_.Create(device_.D3DDevice(), vertices, sizeof(vertices),
                              sizeof(Vertex))) {
        return false;
    }

    static const uint32_t indices[] = { 0, 1, 2 }; // один треугольник
    if (!indexBuffer_.Create(device_.D3DDevice(), indices, ARRAYSIZE(indices))) {
        return false;
    }

    // --- 5. Per-frame constant buffer (MVP-матрица) ---
    // float4x4 в HLSL = 64 байта; cbuffer всегда кратен 16 байтам.
    if (!frameConstants_.Create(device_.D3DDevice(), device_.Context(),
                                sizeof(DirectX::XMMATRIX))) {
        return false;
    }

    // --- 6. Состояние растеризатора (явное, чтобы не зависеть от дефолтов) ---
    {
        D3D11_RASTERIZER_DESC desc {};
        desc.FillMode = D3D11_FILL_SOLID;     // залитые треугольники
        desc.CullMode = D3D11_CULL_NONE;      // не отбраковывать по обходу
        desc.FrontCounterClockwise = TRUE;    // передняя грань — против часовой
        desc.DepthClipEnable = TRUE;
        // Остальные поля (scissor, depth bias, multisample) — нули/дефолты.

        ID3D11RasterizerState* rawState = nullptr;
        DSIM_REQUIRE(device_.D3DDevice()->CreateRasterizerState(&desc, &rawState));
        rasterizerState_.Attach(rawState);
    }

    return true;
}

void Game::OnUpdate(float deltaTime)
{
    // Подсчёт FPS: копим время и кадры, заголовок обновляем раз в 0.5 секунды.
    fpsTimer_ += deltaTime;
    ++frameCounter_;

    if (fpsTimer_ >= 0.5f) {
        const double fps = static_cast<double>(frameCounter_) / fpsTimer_;
        MainWindow().SetTitle(std::format(L"Driving Sim | {:.1f} FPS", fps));

        fpsTimer_ = 0.0f;
        frameCounter_ = 0;
    }

    // Медленное вращение треугольника — наглядная демонстрация того,
    // что constant buffer обновляется каждый кадр и влияет на картинку.
    rotation_ += deltaTime * 0.5f;
}

void Game::OnRender()
{
    // MVP-матрица. Камеры ещё нет (M2), поэтому MVP == модельная матрица
    // вращения. XMMATRIX передаётся в HLSL float4x4 как есть: раскладка
    // в памяти совместима (стандартный паттерн всех DX11-примеров).
    const DirectX::XMMATRIX viewProj = DirectX::XMMatrixRotationZ(rotation_);
    frameConstants_.Update(&viewProj, sizeof(viewProj));

    // Очистка фона (цвет в линейном пространстве, R11G11B10F его принимает).
    const float clearColor[4] = { 0.06f, 0.08f, 0.11f, 1.0f };
    device_.BeginFrame(clearColor);

    // --- Состояние пайплайна для треугольника ---
    ID3D11DeviceContext* context = device_.Context();

    context->IASetInputLayout(inputLayout_.Get());

    ID3D11Buffer* vertexBuffers[] = { vertexBuffer_.Get() };
    const UINT stride = sizeof(Vertex);
    const UINT offset = 0;
    context->IASetVertexBuffers(/*StartSlot=*/0, /*NumBuffers=*/1, vertexBuffers,
                                &stride, &offset);

    context->IASetIndexBuffer(indexBuffer_.Get(), DXGI_FORMAT_R32_UINT, /*Offset=*/0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    // Явное состояние растеризатора: без него пайплайн использует дефолты,
    // а дефолтный CullMode в DX11 зависит от версии рантайма/драйвера.
    // CULL_NONE — не отбраковывать треугольники по порядку обхода
    // (на M1 это страховка; с M2 добавим нормальные материалы и тени).
    context->RSSetState(rasterizerState_.Get());

    context->VSSetShader(vertexShader_.Get(), /*pClassInstances=*/nullptr, 0);
    context->PSSetShader(pixelShader_.Get(), /*pClassInstances=*/nullptr, 0);

    ID3D11Buffer* constantBuffers[] = { frameConstants_.Get() };
    context->VSSetConstantBuffers(/*StartSlot=*/0, /*NumBuffers=*/1, constantBuffers);

    // DrawIndexed: 3 вершины, старт с индекса 0, вершинный сдвиг 0.
    context->DrawIndexed(/*IndexCount=*/3, /*StartIndexLocation=*/0, /*BaseVertexLocation=*/0);

    device_.EndFrame();
}

void Game::OnResize(uint32_t width, uint32_t height)
{
    device_.Resize(width, height);
}

void Game::OnShutdown()
{
    // COM-ресурсы освободятся деструкторами ComPtr автоматически.
    device_.Shutdown();

    dsim::LogWrite(dsim::LogLevel::Info, "Game shutdown");
}

std::wstring Game::ExeDirectory()
{
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);

    const std::wstring fullPath(path);
    return fullPath.substr(0, fullPath.find_last_of(L"\\/") + 1); // с завершающим слэшем
}

} // namespace game