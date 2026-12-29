#include "Device.h"

#include <Engine/Core/HrCheck.h>
#include <Engine/Core/Log.h>

#include <format>
#include <fstream>

namespace dsim::gfx {
namespace {

// FLIP_DISCARD поддерживает RGBA8. Шейдер уже закодировал цвет в sRGB,
// поэтому RTV должен записать его без повторной конверсии (решение №6).
constexpr DXGI_FORMAT kBackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

} // namespace

bool Device::Init(const DeviceConfig& config)
{
    window_ = config.window;
    vsync_ = config.vsync;
    temporalMaskEnabled_ = config.temporalMask;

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
    CreateHdrScene();
    CreateBloomBuffers();
    CreatePostSampler();
    CreateDepthBuffer();
    CreateNormalBuffer();
    CreateAmbientBuffer();
    CreateMaterialBuffers();
    if (temporalMaskEnabled_) CreateTemporalMask();
    CreateSsaoBuffer();
    CreateDepthStencilState();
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

DXGI_SWAP_CHAIN_DESC1 Device::BuildSwapChainDesc() const
{
    DXGI_SWAP_CHAIN_DESC1 desc {};
    desc.SampleDesc.Count = 1;      // без MSAA (появится вместе с пост-обработкой)
    desc.SampleDesc.Quality = 0;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;           // flip-модель: минимум 2 буфера
    desc.Width = width_;
    desc.Height = height_;
    desc.Format = kBackBufferFormat;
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

    const DXGI_SWAP_CHAIN_DESC1 desc = BuildSwapChainDesc();
    IDXGISwapChain1* rawSwapChain = nullptr;
    DSIM_REQUIRE(factory->CreateSwapChainForHwnd(
        device_.Get(), window_, &desc, nullptr, nullptr, &rawSwapChain));
    swapChain_.Attach(rawSwapChain);

    // Запрещаем переключение в полный экран по Alt+Enter (окно всегда оконное).
    DSIM_REQUIRE(factory->MakeWindowAssociation(window_, DXGI_MWA_NO_ALT_ENTER));

    LogWrite(LogLevel::Info,
             std::format("Swap chain created: {}x{} FLIP_DISCARD format 0x{:X}",
                         width_, height_,
                         static_cast<unsigned int>(desc.Format)));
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

void Device::CreateHdrScene()
{
    // RGBA16F сохраняет значения света больше 1 до тонмаппинга.
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = width_;
    desc.Height = height_;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D* texture = nullptr;
    DSIM_REQUIRE(device_->CreateTexture2D(&desc, nullptr, &texture));
    hdrScene_.Attach(texture);
    ID3D11RenderTargetView* target = nullptr;
    DSIM_REQUIRE(device_->CreateRenderTargetView(texture, nullptr, &target));
    hdrSceneTarget_.Attach(target);
    ID3D11ShaderResourceView* view = nullptr;
    DSIM_REQUIRE(device_->CreateShaderResourceView(texture, nullptr, &view));
    hdrSceneView_.Attach(view);
}

void Device::CreateBloomBuffers()
{
    // Два буфера для последовательных проходов: яркие пиксели и размытие.
    // Деление с округлением вверх сохраняет даже окно размером в один пиксель.
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = (width_ + 1) / 2;
    desc.Height = (height_ + 1) / 2;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    for (size_t i = 0; i < bloomTextures_.size(); ++i) {
        ID3D11Texture2D* texture = nullptr;
        DSIM_REQUIRE(device_->CreateTexture2D(&desc, nullptr, &texture));
        bloomTextures_[i].Attach(texture);
        ID3D11RenderTargetView* target = nullptr;
        DSIM_REQUIRE(device_->CreateRenderTargetView(texture, nullptr, &target));
        bloomTargets_[i].Attach(target);
        ID3D11ShaderResourceView* view = nullptr;
        DSIM_REQUIRE(device_->CreateShaderResourceView(texture, nullptr, &view));
        bloomViews_[i].Attach(view);
    }
}

void Device::CreatePostSampler()
{
    D3D11_SAMPLER_DESC desc {};
    desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    desc.AddressU = desc.AddressV = desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    desc.MaxLOD = D3D11_FLOAT32_MAX;
    ID3D11SamplerState* sampler = nullptr;
    DSIM_REQUIRE(device_->CreateSamplerState(&desc, &sampler));
    postSampler_.Attach(sampler);
}

void Device::CreateDepthBuffer()
{
    // Одна текстура с типом памяти R24G8_TYPELESS. Разные представления
    // позволяют использовать её как depth/stencil и затем читать глубину.
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = width_;
    desc.Height = height_;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R24G8_TYPELESS;
    desc.SampleDesc.Count = 1;      // без MSAA (как и backbuffer)
    desc.SampleDesc.Quality = 0;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = 0;
    desc.MiscFlags = 0;

    ID3D11Texture2D* rawTexture = nullptr;
    DSIM_REQUIRE(device_->CreateTexture2D(&desc, nullptr, &rawTexture));
    depthStencilBuffer_.Attach(rawTexture);

    ID3D11DepthStencilView* rawDepthStencilView = nullptr;
    D3D11_DEPTH_STENCIL_VIEW_DESC depthDesc {};
    depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    depthDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    DSIM_REQUIRE(device_->CreateDepthStencilView(depthStencilBuffer_.Get(), &depthDesc,
                                                 &rawDepthStencilView));
    depthStencilView_.Attach(rawDepthStencilView);

    D3D11_SHADER_RESOURCE_VIEW_DESC readDesc {};
    readDesc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    readDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    readDesc.Texture2D.MipLevels = 1;
    ID3D11ShaderResourceView* readView = nullptr;
    DSIM_REQUIRE(device_->CreateShaderResourceView(depthStencilBuffer_.Get(), &readDesc, &readView));
    depthReadView_.Attach(readView);
}

void Device::CreateNormalBuffer()
{
    // RGBA16F хранит отрицательные и положительные компоненты мировой нормали.
    // Альфа = 0 обозначает фон, 1 — поверхность, 1 + маска SSR — лужи.
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = width_;
    desc.Height = height_;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D* texture = nullptr;
    DSIM_REQUIRE(device_->CreateTexture2D(&desc, nullptr, &texture));
    normalBuffer_.Attach(texture);
    ID3D11RenderTargetView* target = nullptr;
    DSIM_REQUIRE(device_->CreateRenderTargetView(texture, nullptr, &target));
    normalTarget_.Attach(target);
    ID3D11ShaderResourceView* view = nullptr;
    DSIM_REQUIRE(device_->CreateShaderResourceView(texture, nullptr, &view));
    normalView_.Attach(view);
}

void Device::CreateSsaoBuffer()
{
    // Один канал: 1 — освещено, 0 — полностью перекрыто.
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = (width_ + 1) / 2;
    desc.Height = (height_ + 1) / 2;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D* texture = nullptr;
    DSIM_REQUIRE(device_->CreateTexture2D(&desc, nullptr, &texture));
    ssaoBuffer_.Attach(texture);
    ID3D11RenderTargetView* target = nullptr;
    DSIM_REQUIRE(device_->CreateRenderTargetView(texture, nullptr, &target));
    ssaoTarget_.Attach(target);
    ID3D11ShaderResourceView* view = nullptr;
    DSIM_REQUIRE(device_->CreateShaderResourceView(texture, nullptr, &view));
    ssaoView_.Attach(view);
}

void Device::CreateAmbientBuffer()
{
    // Отдельная составляющая фонового света нужна, чтобы SSAO не гасил солнце.
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = width_;
    desc.Height = height_;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D* texture = nullptr;
    DSIM_REQUIRE(device_->CreateTexture2D(&desc, nullptr, &texture));
    ambientBuffer_.Attach(texture);
    ID3D11RenderTargetView* target = nullptr;
    DSIM_REQUIRE(device_->CreateRenderTargetView(texture, nullptr, &target));
    ambientTarget_.Attach(target);
    ID3D11ShaderResourceView* view = nullptr;
    DSIM_REQUIRE(device_->CreateShaderResourceView(texture, nullptr, &view));
    ambientView_.Attach(view);
}

void Device::CreateMaterialBuffers()
{
    // Пока используем RGBA16F для обоих буферов: параметры Blinn–Phong
    // (например, shininess) не обязаны помещаться в диапазон 0..1.
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = width_;
    desc.Height = height_;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    for (size_t i = 0; i < materialBuffers_.size(); ++i) {
        ID3D11Texture2D* texture = nullptr;
        DSIM_REQUIRE(device_->CreateTexture2D(&desc, nullptr, &texture));
        materialBuffers_[i].Attach(texture);
        ID3D11RenderTargetView* target = nullptr;
        DSIM_REQUIRE(device_->CreateRenderTargetView(texture, nullptr, &target));
        materialTargets_[i].Attach(target);
        ID3D11ShaderResourceView* view = nullptr;
        DSIM_REQUIRE(device_->CreateShaderResourceView(texture, nullptr, &view));
        materialViews_[i].Attach(view);
    }

    desc.Format = DXGI_FORMAT_R16G16_FLOAT;
    ComPtr<ID3D11Texture2D> velocity;
    ID3D11Texture2D* texture = nullptr;
    DSIM_REQUIRE(device_->CreateTexture2D(&desc, nullptr, &texture));
    velocity.Attach(texture);
    ID3D11RenderTargetView* target = nullptr;
    DSIM_REQUIRE(device_->CreateRenderTargetView(texture, nullptr, &target));
    velocityTarget_.Attach(target);
    ID3D11ShaderResourceView* view = nullptr;
    DSIM_REQUIRE(device_->CreateShaderResourceView(texture, nullptr, &view));
    velocityView_.Attach(view);
}

void Device::CreateTemporalMask()
{
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = width_;
    desc.Height = height_;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D* texture = nullptr;
    DSIM_REQUIRE(device_->CreateTexture2D(&desc, nullptr, &texture));
    temporalMask_.Attach(texture);
    ID3D11RenderTargetView* target = nullptr;
    DSIM_REQUIRE(device_->CreateRenderTargetView(texture, nullptr, &target));
    temporalMaskTarget_.Attach(target);
    ID3D11ShaderResourceView* view = nullptr;
    DSIM_REQUIRE(device_->CreateShaderResourceView(texture, nullptr, &view));
    temporalMaskView_.Attach(view);
}

void Device::CreateDepthStencilState()
{
    // Состояние depth-stencil ВКЛЮЧАЕТ depth test. Это отдельный объект от
    // растеризатора: в D3D11_RASTERIZER_DESC поля DepthEnable НЕТ — включение
    // depth test живёт именно здесь (частая ошибка — искать его в rasterizer).
    //
    // Дефолтное состояние (если не вызывать OMSetDepthStencilState) имеет
    // DepthEnable = FALSE — т.е. depth test выключен, и порядок отрисовки
    // объектов решает, кто «виден». Нам нужен настоящий Z-тест.
    D3D11_DEPTH_STENCIL_DESC desc {};
    desc.DepthEnable = TRUE;                      // включаем сравнение глубины
    desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; // разрешить запись глубины
    desc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL; // ближний пиксель перекрывает дальний
    // Stencil не используется (M2): выключен. Остальные поля (StencilReadMask,
    // FrontFace/BackFace-стеноп-описания) остаются zero-init и неважны.
    desc.StencilEnable = FALSE;

    ID3D11DepthStencilState* rawState = nullptr;
    DSIM_REQUIRE(device_->CreateDepthStencilState(&desc, &rawState));
    depthStencilState_.Attach(rawState);
}

void Device::BeginFrame(const float clearColor[4], bool hdrScene)
{
    // Текстуру нельзя одновременно читать как SRV и писать в неё как RTV.
    ID3D11ShaderResourceView* empty[] = { nullptr, nullptr, nullptr, nullptr,
                                          nullptr, nullptr, nullptr, nullptr };
    context_->PSSetShaderResources(2, 8, empty);
    ID3D11RenderTargetView* target = hdrScene ? hdrSceneTarget_.Get() : renderTargetView_.Get();
    ID3D11RenderTargetView* renderTargets[] = { target };
    context_->OMSetRenderTargets(1, renderTargets, depthStencilView_.Get());

    // Depth test включается ОТДЕЛЬНЫМ состоянием (не растеризатором!):
    // DepthEnable живёт в ID3D11DepthStencilState, см. CreateDepthStencilState.
    // StencilRef = 0 — stencil не используется.
    context_->OMSetDepthStencilState(depthStencilState_.Get(), /*StencilRef=*/0);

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

    // 3. Очищаем backbuffer (фон кадра) и depth buffer.
    //    Глубина очищается ЕДИНИЦЕЙ (максимальное удаление): тогда любой
    //    объект пройдёт depth test (LESS_EQUAL) на первом же кадре.
    context_->ClearRenderTargetView(target, clearColor);
    const float noNormal[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    context_->ClearRenderTargetView(normalTarget_.Get(), noNormal);
    context_->ClearRenderTargetView(velocityTarget_.Get(), noNormal);
    context_->ClearRenderTargetView(ambientTarget_.Get(), noNormal);
    for (const auto& materialTarget : materialTargets_) {
        context_->ClearRenderTargetView(materialTarget.Get(), noNormal);
    }
    if (temporalMaskEnabled_) context_->ClearRenderTargetView(temporalMaskTarget_.Get(), noNormal);
    context_->ClearDepthStencilView(depthStencilView_.Get(),
                                    D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL,
                                    /*Depth=*/1.0f, /*Stencil=*/0);
}

void Device::BeginGeometry()
{
    // Слот 3 может быть пустым; скорость всегда пишется в SV_Target4.
    ID3D11RenderTargetView* targets[] = { materialTargets_[0].Get(), normalTarget_.Get(),
                                          materialTargets_[1].Get(), temporalMaskTarget_.Get(),
                                          velocityTarget_.Get() };
    context_->OMSetRenderTargets(ARRAYSIZE(targets), targets, depthStencilView_.Get());
}

void Device::BeginLighting(ID3D11RenderTargetView* shadowHistory, ID3D11RenderTargetView* shadowDepth)
{
    // Переключение отвязывает буферы геометрии и DSV перед их чтением.
    ID3D11RenderTargetView* targets[] = { hdrSceneTarget_.Get(), ambientTarget_.Get(),
                                          shadowHistory, shadowDepth };
    context_->OMSetRenderTargets(shadowHistory && shadowDepth ? 4 : 2, targets, nullptr);
    D3D11_VIEWPORT viewport {};
    viewport.Width = static_cast<float>(width_);
    viewport.Height = static_cast<float>(height_);
    viewport.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &viewport);
}

void Device::BeginPostProcess()
{
    // Привязка backbuffer отвязывает HDR-RTV. Глубина на этом проходе не нужна.
    ID3D11RenderTargetView* target = renderTargetView_.Get();
    context_->OMSetRenderTargets(1, &target, nullptr);
    D3D11_VIEWPORT viewport {};
    viewport.Width = static_cast<float>(width_);
    viewport.Height = static_cast<float>(height_);
    viewport.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &viewport);
}

void Device::BeginBloomPass(uint32_t index)
{
    // Перед записью отвязываем SRV предыдущего прохода.
    ID3D11ShaderResourceView* empty = nullptr;
    context_->PSSetShaderResources(3, 1, &empty);
    ID3D11RenderTargetView* target = bloomTargets_[index].Get();
    context_->OMSetRenderTargets(1, &target, nullptr);
    D3D11_VIEWPORT viewport {};
    viewport.Width = static_cast<float>((width_ + 1) / 2);
    viewport.Height = static_cast<float>((height_ + 1) / 2);
    viewport.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &viewport);
}

void Device::BeginSsaoPass()
{
    // AO предыдущего кадра больше не читается — теперь можно записать новый.
    ID3D11ShaderResourceView* empty = nullptr;
    context_->PSSetShaderResources(6, 1, &empty);
    ID3D11RenderTargetView* target = ssaoTarget_.Get();
    context_->OMSetRenderTargets(1, &target, nullptr);
    D3D11_VIEWPORT viewport {};
    viewport.Width = static_cast<float>((width_ + 1) / 2);
    viewport.Height = static_cast<float>((height_ + 1) / 2);
    viewport.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &viewport);
}

void Device::EndFrame()
{
    // Present(syncInterval, flags):
    //   1 — ждать вертикальную синхронизацию (FPS не выше частоты монитора);
    //   0 — без ожидания (максимальный FPS, возможны разрывы кадра).
    // Обработку DXGI_ERROR_DEVICE_REMOVED отложим до M2.
    DSIM_REQUIRE(swapChain_->Present(vsync_ ? 1 : 0, /*SyncInterval=*/0));
}

bool Device::CaptureFrameRaw(const std::wstring& path) const
{
    // Тестовая утилита (см. --screenshot в Game.cpp): GPU-кадр напрямую
    // в файл, минуя экран.
    //
    // Цепочка: backbuffer (в который рисовали) -> staging-текстура
    // (D3D11_USAGE_STAGING + CPU_ACCESS_READ — единственная текстура, из
    // которой CPU может прочитать пиксели) -> Map -> файл.
    //
    // Вызывать ДО Present: после Present swap chain переключит буфер,
    // и GetBuffer(0) вернёт уже другой (пустой) backbuffer.
    ID3D11Texture2D* backBuffer = nullptr;
    if (FAILED(swapChain_->GetBuffer(/*Buffer=*/0, IID_PPV_ARGS(&backBuffer)))) {
        return false;
    }

    D3D11_TEXTURE2D_DESC desc {};
    backBuffer->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;

    ID3D11Texture2D* staging = nullptr;
    const bool created = SUCCEEDED(device_->CreateTexture2D(&desc, nullptr, &staging));
    if (!created) {
        backBuffer->Release();
        return false;
    }

    // CopyResource требует одинаковых формата и размера — копируем как есть.
    context_->CopyResource(staging, backBuffer);

    D3D11_MAPPED_SUBRESOURCE mapped {};
    if (SUCCEEDED(context_->Map(staging, /*SubResource=*/0, D3D11_MAP_READ,
                                /*MapFlags=*/0, &mapped))) {
        // Формат файла: 16-байтный заголовок {magic, width, height, pitch}
        // (все uint32 LE), затем width*4 байт RGBA на каждую строку
        // (pitch-выравнивание строк пропускаем).
        struct RawHeader
        {
            uint32_t magic;  // 'SRAW' = 0x57415253
            uint32_t width;
            uint32_t height;
            uint32_t pitch;
        } header { 0x57415253u, desc.Width, desc.Height, mapped.RowPitch };

        std::ofstream file(path, std::ios::binary);
        if (file) {
            file.write(reinterpret_cast<const char*>(&header), sizeof(header));
            // Пишем строки ЦЕЛИКОМ (вместе с padding до RowPitch) — тогда
            // смещение пикселя = 16 + y*header.pitch + x*4 без сюрпризов.
            const uint8_t* src = static_cast<const uint8_t*>(mapped.pData);
            for (uint32_t row = 0; row < desc.Height; ++row) {
                file.write(reinterpret_cast<const char*>(src + row * mapped.RowPitch),
                           mapped.RowPitch);
            }
        }
        context_->Unmap(staging, /*SubResource=*/0);
    }

    staging->Release();
    backBuffer->Release();
    return true;
}

void Device::Resize(uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0 || (width == width_ && height == height_)) {
        return;
    }

    // Отвязываем представления перед освобождением и пересозданием буферов.
    context_->OMSetRenderTargets(0, nullptr, nullptr);
    ID3D11ShaderResourceView* empty[] = { nullptr, nullptr, nullptr, nullptr,
                                          nullptr, nullptr, nullptr, nullptr };
    context_->PSSetShaderResources(2, 8, empty);
    renderTargetView_.Reset();
    hdrSceneView_.Reset();
    hdrSceneTarget_.Reset();
    hdrScene_.Reset();
    for (size_t i = 0; i < bloomTextures_.size(); ++i) {
        bloomViews_[i].Reset();
        bloomTargets_[i].Reset();
        bloomTextures_[i].Reset();
    }

    // DSV тоже освобождаем: depth-текстура пересоздаётся под новый размер.
    depthStencilView_.Reset();
    depthReadView_.Reset();
    depthStencilBuffer_.Reset();
    normalView_.Reset();
    normalTarget_.Reset();
    velocityView_.Reset();
    velocityTarget_.Reset();
    normalBuffer_.Reset();
    ambientView_.Reset();
    ambientTarget_.Reset();
    ambientBuffer_.Reset();
    for (size_t i = 0; i < materialBuffers_.size(); ++i) {
        materialViews_[i].Reset();
        materialTargets_[i].Reset();
        materialBuffers_[i].Reset();
    }
    temporalMaskView_.Reset();
    temporalMaskTarget_.Reset();
    temporalMask_.Reset();
    ssaoView_.Reset();
    ssaoTarget_.Reset();
    ssaoBuffer_.Reset();

    // BufferCount = 0 — сохранить текущее количество буферов.
    DSIM_REQUIRE(swapChain_->ResizeBuffers(
        /*BufferCount=*/0, width, height, kBackBufferFormat, /*Flags=*/0));

    width_ = width;
    height_ = height;
    CreateRenderTargetView();
    CreateHdrScene();
    CreateBloomBuffers();
    CreateDepthBuffer();
    CreateNormalBuffer();
    CreateAmbientBuffer();
    CreateMaterialBuffers();
    if (temporalMaskEnabled_) CreateTemporalMask();
    CreateSsaoBuffer();

    LogWrite(LogLevel::Info, std::format("Swap chain resized: {}x{}", width_, height_));
}

void Device::Shutdown()
{
    // Освобождение в обратном порядке создания. ComPtr сам вызовет Release().
    depthStencilState_.Reset();
    depthStencilView_.Reset();
    depthReadView_.Reset();
    depthStencilBuffer_.Reset();
    normalView_.Reset();
    normalTarget_.Reset();
    velocityView_.Reset();
    velocityTarget_.Reset();
    normalBuffer_.Reset();
    ambientView_.Reset();
    ambientTarget_.Reset();
    ambientBuffer_.Reset();
    for (size_t i = 0; i < materialBuffers_.size(); ++i) {
        materialViews_[i].Reset();
        materialTargets_[i].Reset();
        materialBuffers_[i].Reset();
    }
    temporalMaskView_.Reset();
    temporalMaskTarget_.Reset();
    temporalMask_.Reset();
    ssaoView_.Reset();
    ssaoTarget_.Reset();
    ssaoBuffer_.Reset();
    hdrSceneView_.Reset();
    hdrSceneTarget_.Reset();
    hdrScene_.Reset();
    for (size_t i = 0; i < bloomTextures_.size(); ++i) {
        bloomViews_[i].Reset();
        bloomTargets_[i].Reset();
        bloomTextures_[i].Reset();
    }
    postSampler_.Reset();
    renderTargetView_.Reset();
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();
    LogWrite(LogLevel::Info, "Device shutdown");
}

} // namespace dsim::gfx
