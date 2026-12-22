#include "Device.h"

#include <Engine/Core/HrCheck.h>
#include <Engine/Core/Log.h>

#include <format>

namespace dsim::gfx {
namespace {

// Кандидаты формата backbuffer'а: сначала HDR (R11G11B10F — 11 бит на канал
// R/G, 10 на B, без альфы), чтобы не переделывать пайплайн в M4 (PBR) и M7
// (пост-обработка). Некоторые драйверы не поддерживают HDR-формат как
// backbuffer swap chain'а — тогда падаем на RGBA8 (см. CreateSwapChain).
// С M7 картинка всё равно пойдёт через оффскринный HDR-таргет с тонмаппингом,
// так что RGBA8 в backbuffer'е нас не ограничивает.
// См. docs/ARCHITECTURE.md, решение #6.
constexpr DXGI_FORMAT kBackBufferFormatCandidates[] = {
    DXGI_FORMAT_R11G11B10_FLOAT,
    DXGI_FORMAT_R8G8B8A8_UNORM,
};

// Конвертация wide-строки (UTF-16) в UTF-8 — для логирования имён адаптеров.
std::string ToUtf8(const std::wstring& text)
{
    if (text.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                         static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        result.data(), size, nullptr, nullptr);
    return result;
}

} // namespace

bool Device::Init(const DeviceConfig& config)
{
    window_ = config.window;
    vsync_ = config.vsync;

    // Если размеры не заданы — берём фактическую клиентскую область:
    // окно с рамкой меньше запрошенного внешнего размера.
    width_ = config.width;
    height_ = config.height;
    if (width_ == 0 || height_ == 0) {
        RECT clientRect {};
        GetClientRect(window_, &clientRect);
        width_ = static_cast<uint32_t>(clientRect.right - clientRect.left);
        height_ = static_cast<uint32_t>(clientRect.bottom - clientRect.top);
    }

    if (!CreateDevice()) {
        return false;
    }
    if (!CreateSwapChain()) {
        return false;
    }
    CreateRenderTargetView();
    return true;
}

bool Device::CreateDevice()
{
    // Запрашиваем максимально доступный feature level с откатами.
    // Наши шейдеры — SM 5.0, поэтому целевой уровень 11.0.
    D3D_FEATURE_LEVEL requestedLevels[] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };
    D3D_FEATURE_LEVEL achievedLevel = D3D_FEATURE_LEVEL_10_0;

    UINT flags = 0;
#ifdef _DEBUG
    // Debug layer: подробные ошибки COM, валидация misuse API,
    // интеграция с RenderDoc/PIX. Есть только если у драйвера установлены
    // debug-компоненты (их ставит Visual Studio).
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    ID3D11Device* rawDevice = nullptr;
    ID3D11DeviceContext* rawContext = nullptr;

    HRESULT hr = D3D11CreateDevice(
        /*pAdapter=*/nullptr, // nullptr = видеоадаптер по умолчанию (дискретный)
        D3D_DRIVER_TYPE_HARDWARE,
        /*pDriver=*/nullptr,
        flags,
        requestedLevels, ARRAYSIZE(requestedLevels),
        D3D11_SDK_VERSION,
        &rawDevice, &achievedLevel, &rawContext);

    // Если debug layer недоступен — пересоздаём без него (не фатально).
    if (FAILED(hr) && (flags & D3D11_CREATE_DEVICE_DEBUG) != 0) {
        LogWrite(LogLevel::Warn,
                 "D3D11 debug layer unavailable, falling back to release device");
        hr = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, /*flags=*/0,
            requestedLevels, ARRAYSIZE(requestedLevels), D3D11_SDK_VERSION,
            &rawDevice, &achievedLevel, &rawContext);
    }

    DSIM_REQUIRE(hr); // бросит std::runtime_error с кодом HRESULT при неудаче
    device_.Attach(rawDevice);
    context_.Attach(rawContext);

    // Логируем адаптер и достигнутый уровень — полезно для диагностики.
    // Формат строки широкий (wstring в аргументах), результат переводим в UTF-8.
    IDXGIDevice* rawDxgi = nullptr;
    DSIM_REQUIRE(device_->QueryInterface(__uuidof(IDXGIDevice),
                                         reinterpret_cast<void**>(&rawDxgi)));
    ComPtr<IDXGIDevice> dxgiDevice;
    dxgiDevice.Attach(rawDxgi);

    IDXGIAdapter* rawAdapter = nullptr;
    DSIM_REQUIRE(dxgiDevice->GetAdapter(&rawAdapter));
    ComPtr<IDXGIAdapter> adapter;
    adapter.Attach(rawAdapter);

    DXGI_ADAPTER_DESC desc {};
    adapter->GetDesc(&desc);

    LogWrite(LogLevel::Info, ToUtf8(std::format(
        L"Adapter: {} | VRAM: {} MB | Feature level: 0x{:04X}",
        desc.Description,
        desc.DedicatedVideoMemory / (1024 * 1024),
        static_cast<unsigned int>(achievedLevel))));
    return true;
}

DXGI_SWAP_CHAIN_DESC1 Device::BuildSwapChainDesc(DXGI_FORMAT format) const
{
    DXGI_SWAP_CHAIN_DESC1 desc {};
    desc.SampleDesc.Count = 1;      // без MSAA (появится вместе с пост-обработкой)
    desc.SampleDesc.Quality = 0;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;           // flip-модель: минимум 2 буфера
    desc.Width = width_;
    desc.Height = height_;
    desc.Format = format;
    desc.Flags = 0;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; // современная flip-модель
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    desc.Scaling = DXGI_SCALING_STRETCH; // масштабирование при несовпадении размеров
    // Частота обновления не задаётся — берётся режим монитора по умолчанию.
    return desc;
}

bool Device::CreateSwapChain()
{
    // Flip-модель требует IDXGIFactory2 (создаём свой, независимый от устройства).
    IDXGIFactory2* rawFactory = nullptr;
    DSIM_REQUIRE(CreateDXGIFactory2(/*Flags=*/0, __uuidof(IDXGIFactory2),
                                    reinterpret_cast<void**>(&rawFactory)));
    ComPtr<IDXGIFactory2> factory;
    factory.Attach(rawFactory);

    // Пробуем форматы по убыванию «крутизны»: если драйвер не поддерживает
    // HDR-backbuffer, падаем на RGBA8 и предупреждаем в логе.
    IDXGISwapChain1* rawSwapChain = nullptr;
    HRESULT lastHr = E_FAIL;
    for (DXGI_FORMAT format : kBackBufferFormatCandidates) {
        const DXGI_SWAP_CHAIN_DESC1 desc = BuildSwapChainDesc(format);
        lastHr = factory->CreateSwapChainForHwnd(
            device_.Get(), window_, &desc,
            /*pFullscreenDesc=*/nullptr, /*pRestrictions=*/nullptr, &rawSwapChain);

        if (SUCCEEDED(lastHr)) {
            backBufferFormat_ = format;
            break;
        }
        LogWrite(LogLevel::Warn,
                 std::format("Swap chain format 0x{:X} rejected by driver (0x{:08X}), "
                             "trying next candidate",
                             static_cast<unsigned int>(format),
                             static_cast<unsigned int>(lastHr)));
    }
    DSIM_REQUIRE(lastHr); // если не подошёл ни один формат — бросаем с кодом
    swapChain_.Attach(rawSwapChain);

    // Запрещаем переключение в полный экран по Alt+Enter (окно всегда оконное).
    DSIM_REQUIRE(factory->MakeWindowAssociation(window_, DXGI_MWA_NO_ALT_ENTER));

    LogWrite(LogLevel::Info,
             std::format("Swap chain created: {}x{} FLIP_DISCARD format 0x{:X}",
                         width_, height_,
                         static_cast<unsigned int>(backBufferFormat_)));
    return true;
}

void Device::CreateRenderTargetView()
{
    // У flip-модели индекс backbuffer'а всегда 0.
    ID3D11Texture2D* rawTexture = nullptr;
    DSIM_REQUIRE(swapChain_->GetBuffer(/*BufferIndex=*/0, __uuidof(ID3D11Texture2D),
                                       reinterpret_cast<void**>(&rawTexture)));
    ComPtr<ID3D11Texture2D> backBuffer;
    backBuffer.Attach(rawTexture);

    ID3D11RenderTargetView* rawRenderTargetView = nullptr;
    DSIM_REQUIRE(device_->CreateRenderTargetView(backBuffer.Get(), /*pDesc=*/nullptr,
                                                  &rawRenderTargetView));
    renderTargetView_.Attach(rawRenderTargetView);
}

void Device::BeginFrame(const float clearColor[4])
{
    // 1. Назначаем render target и depth-stencil view (её пока нет — nullptr).
    ID3D11RenderTargetView* renderTargets[] = { renderTargetView_.Get() };
    context_->OMSetRenderTargets(1, renderTargets, /*pDepthStencilView=*/nullptr);

    // 2. Viewport = вся клиентская область. Ставится каждый кадр — состояние
    //    контекста могло измениться, а полагаться на это незачем.
    D3D11_VIEWPORT viewport {};
    viewport.TopLeftX = 0.0f;
    viewport.TopLeftY = 0.0f;
    viewport.Width = static_cast<float>(width_);
    viewport.Height = static_cast<float>(height_);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &viewport);

    // 3. Очищаем backbuffer (фон кадра).
    context_->ClearRenderTargetView(renderTargetView_.Get(), clearColor);
}

void Device::EndFrame()
{
    // Present(syncInterval, flags):
    //   1 — ждать вертикальную синхронизацию (FPS не выше частоты монитора);
    //   0 — без ожидания (максимальный FPS, возможны разрывы кадра).
    // Обработку DXGI_ERROR_DEVICE_REMOVED отложим до M2.
    DSIM_REQUIRE(swapChain_->Present(vsync_ ? 1 : 0, /*SyncInterval=*/0));
}

void Device::Resize(uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0 || (width == width_ && height == height_)) {
        return;
    }

    // RTV ссылается на старый backbuffer — освобождаем ДО ResizeBuffers.
    renderTargetView_.Reset();

    // BufferCount = 0 — сохранить текущее количество буферов.
    DSIM_REQUIRE(swapChain_->ResizeBuffers(
        /*BufferCount=*/0, width, height, backBufferFormat_, /*Flags=*/0));

    width_ = width;
    height_ = height;
    CreateRenderTargetView();

    LogWrite(LogLevel::Info, std::format("Swap chain resized: {}x{}", width_, height_));
}

void Device::Shutdown()
{
    // Освобождение в обратном порядке создания. ComPtr сам вызовет Release().
    renderTargetView_.Reset();
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();
    LogWrite(LogLevel::Info, "Device shutdown");
}

} // namespace dsim::gfx