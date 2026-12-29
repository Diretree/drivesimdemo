#pragma once

// Устройство DirectX 11: создание, swap chain, render target, resize.
//
// Это ЕДИНСТВЕННОЕ место движка, создающее D3D11-устройство
// (docs/ARCHITECTURE.md, rule про Graphics). Swap chain — очередь буферов,
// в которые GPU рисует кадр, пока дисплей читает предыдущий.
// Flip-модель (FLIP_DISCARD): буферами управляет драйвер, блитов нет.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <d3d11.h>
#include <dxgi1_3.h> // IDXGISwapChain1, IDXGIFactory2, CreateDXGIFactory2

#include <cstdint>
#include <array>
#include <string>

#include <Engine/Graphics/ComPtr.h>

namespace dsim::gfx {

struct DeviceConfig
{
    HWND window = nullptr; // окно для swap chain
    uint32_t width = 0;    // если 0 — берём клиентскую область окна
    uint32_t height = 0;
    bool vsync = true;     // синхронизация Present с частотой монитора
    bool temporalMask = false; // G-buffer для стабилизации теней и эксперимента TAA
};

class Device
{
public:
    Device() = default;
    ~Device() = default; // ComPtr-поля освободят COM-ссылки в деструкторах

    // Device не копируется: владеет эксклюзивными GPU-ресурсами.
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    // Создаёт устройство + swap chain + render target view.
    // При ошибке COM-вызова бросает исключение (DSIM_REQUIRE) —
    // инициализация, исключения допустимы (AGENTS.md).
    bool Init(const DeviceConfig& config);
    void Shutdown();

    // Начать кадр: установить render target, viewport, очистить буфер.
    void BeginFrame(const float clearColor[4], bool hdrScene);
    // Помимо цвета сцены записывать нормали и параметры материала.
    void BeginGeometry();
    // Рассчитать освещение по готовым буферам геометрии.
    void BeginLighting(ID3D11RenderTargetView* shadowHistory = nullptr,
                       ID3D11RenderTargetView* shadowDepth = nullptr);
    // Переключиться с HDR-текстуры на backbuffer для полноэкранного прохода.
    void BeginPostProcess();
    // Установить один из двух HDR-буферов половинного разрешения.
    void BeginBloomPass(uint32_t index);
    void BeginSsaoPass();

    // Закончить кадр: показать его на экране (swap chain Present).
    void EndFrame();
    [[nodiscard]] bool VSyncEnabled() const { return vsync_; }
    void SetVSync(bool enabled) { vsync_ = enabled; }

    // Пересоздать буферы после изменения размера окна.
    void Resize(uint32_t width, uint32_t height);

    // Тестовая утилита: слить текущий backbuffer в raw-фай
    // (заголовок 16 байт + RGBA-пиксели по строкам). Позволяет программно
    // проверить, что ДЕЙСТВИТЕЛЬНО нарисовал GPU (внешние скрипты-анализаторы
    // пикселей; см. --screenshot в Game.cpp).
    // Вызывать между Draw-вызовами и Present (иначе буфер уже переключён).
    bool CaptureFrameRaw(const std::wstring& path) const;

    [[nodiscard]] uint32_t Width() const { return width_; }
    [[nodiscard]] uint32_t Height() const { return height_; }

    // Доступ к «сырым» DX11-интерфейсам — нужен для создания шейдеров/буферов.
    // На M2 будет заменён полноценными классами Graphics (Mesh, Renderer).
    [[nodiscard]] ID3D11Device* D3DDevice() const { return device_.Get(); }
    [[nodiscard]] ID3D11DeviceContext* Context() const { return context_.Get(); }
    // RTV backbuffer'а: нужен ImGui DX11-бэкенду, который рисует в уже
    // привязанный render target (сам OMSetRenderTargets не вызывает).
    [[nodiscard]] ID3D11RenderTargetView* BackBufferView() const { return renderTargetView_.Get(); }
    [[nodiscard]] ID3D11ShaderResourceView* HdrSceneView() const { return hdrSceneView_.Get(); }
    [[nodiscard]] ID3D11ShaderResourceView* BloomView(uint32_t index) const { return bloomViews_[index].Get(); }
    [[nodiscard]] ID3D11SamplerState* PostSampler() const { return postSampler_.Get(); }
    [[nodiscard]] ID3D11ShaderResourceView* GeometryNormalView() const { return normalView_.Get(); }
    [[nodiscard]] ID3D11ShaderResourceView* VelocityView() const { return velocityView_.Get(); }
    [[nodiscard]] ID3D11ShaderResourceView* GeometryDepthView() const { return depthReadView_.Get(); }
    [[nodiscard]] ID3D11ShaderResourceView* SsaoView() const { return ssaoView_.Get(); }
    [[nodiscard]] ID3D11ShaderResourceView* AmbientView() const { return ambientView_.Get(); }
    [[nodiscard]] ID3D11ShaderResourceView* MaterialDataView(uint32_t index) const { return materialViews_[index].Get(); }
    [[nodiscard]] ID3D11ShaderResourceView* TemporalMaskView() const { return temporalMaskView_.Get(); }

private:
    bool CreateDevice();
    bool CreateSwapChain();
    void CreateRenderTargetView();
    void CreateHdrScene();
    void CreateBloomBuffers();
    void CreatePostSampler();
    void CreateDepthBuffer();
    void CreateNormalBuffer();
    void CreateAmbientBuffer();
    void CreateMaterialBuffers();
    void CreateTemporalMask();
    void CreateSsaoBuffer();
    void CreateDepthStencilState();

    DXGI_SWAP_CHAIN_DESC1 BuildSwapChainDesc() const;

    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGISwapChain1> swapChain_;
    ComPtr<ID3D11RenderTargetView> renderTargetView_;
    ComPtr<ID3D11Texture2D> hdrScene_;
    ComPtr<ID3D11RenderTargetView> hdrSceneTarget_;
    ComPtr<ID3D11ShaderResourceView> hdrSceneView_;
    std::array<ComPtr<ID3D11Texture2D>, 2> bloomTextures_;
    std::array<ComPtr<ID3D11RenderTargetView>, 2> bloomTargets_;
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> bloomViews_;
    ComPtr<ID3D11SamplerState> postSampler_;

    // Depth-stencil буфер (M2): текстура D24S8 того же размера, что и
    // backbuffer, + DSV для OMSetRenderTargets/ClearDepthStencilView.
    // Пересоздаётся в Resize() вместе с render target'ом.
    ComPtr<ID3D11Texture2D> depthStencilBuffer_;
    ComPtr<ID3D11DepthStencilView> depthStencilView_;
    ComPtr<ID3D11ShaderResourceView> depthReadView_;
    ComPtr<ID3D11Texture2D> normalBuffer_;
    ComPtr<ID3D11RenderTargetView> normalTarget_;
    ComPtr<ID3D11ShaderResourceView> normalView_;
    ComPtr<ID3D11RenderTargetView> velocityTarget_;
    ComPtr<ID3D11ShaderResourceView> velocityView_;
    ComPtr<ID3D11Texture2D> ambientBuffer_;
    ComPtr<ID3D11RenderTargetView> ambientTarget_;
    ComPtr<ID3D11ShaderResourceView> ambientView_;
    // Два буфера: линейный albedo и параметры metallic/roughness/Blinn–Phong.
    std::array<ComPtr<ID3D11Texture2D>, 2> materialBuffers_;
    std::array<ComPtr<ID3D11RenderTargetView>, 2> materialTargets_;
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> materialViews_;
    ComPtr<ID3D11Texture2D> temporalMask_;
    ComPtr<ID3D11RenderTargetView> temporalMaskTarget_;
    ComPtr<ID3D11ShaderResourceView> temporalMaskView_;
    ComPtr<ID3D11Texture2D> ssaoBuffer_;
    ComPtr<ID3D11RenderTargetView> ssaoTarget_;
    ComPtr<ID3D11ShaderResourceView> ssaoView_;

    // Состояние depth-stencil (M2): включает depth test (DepthEnable=TRUE).
    // Создаётся ОДИН раз (от размера буфера не зависит), биндится каждый кадр
    // через OMSetDepthStencilState. Без него depth test выключен (дефолт).
    ComPtr<ID3D11DepthStencilState> depthStencilState_;

    HWND window_ = nullptr;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    bool vsync_ = true;
    bool temporalMaskEnabled_ = false;
};

} // namespace dsim::gfx
