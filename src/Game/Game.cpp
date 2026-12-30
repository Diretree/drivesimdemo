#include "Game.h"
#include "Boulevard.h"
#include "RoadNetwork.h"

#include <Engine/Assets/MeshFactory.h>
#include <Engine/Assets/MeshIO.h>
#include <Engine/Core/HrCheck.h>
#include <Engine/Core/Log.h>
#include <Engine/Render/TemporalSampling.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

// Forward-объявление обработчика сообщений Win32-бэкенда: в imgui_impl_win32.h
// оно спрятано в #if 0, чтобы заголовок не тянул <windows.h> (см. комментарии
// в самом backend'е). Наш .cpp windows.h уже видит через Game.h/Device.h.
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <format>
#include <fstream>
#include <string>

namespace game {
namespace {

// Скорости полёта свободной камеры (единиц сцены в секунду).
constexpr float kMoveSpeed = 6.0f;
constexpr float kSprintSpeed = 18.0f;

// Чувствительность мыши: радиан на пиксель.
constexpr float kMouseSensitivity = 0.005f;

// Скорость изменения высоты солнца: полный доступный диапазон за несколько секунд.
constexpr float kSunSpeed = 0.35f;
constexpr float kMinSunElevation = -0.35f; // немного ниже горизонта — ночь
constexpr float kMaxSunElevation = 1.45f;  // почти зенит, в радианах

// Создаёт состояние растеризатора. COM-ошибка — исключение через
// DSIM_REQUIRE (допустимо: инициализация, см. AGENTS.md).
bool CreateRasterizerState(ID3D11Device* device, D3D11_FILL_MODE fillMode,
                           dsim::ComPtr<ID3D11RasterizerState>& outState,
                           bool shadowPass = false)
{
    D3D11_RASTERIZER_DESC desc {};
    desc.FillMode = fillMode;
    desc.CullMode = D3D11_CULL_BACK;       // отбраковываем задние грани
    // Порядок обхода вершин у MeshFactory — ПРОТИВ часовой при взгляде снаружи
    // (правило правой руки, нормаль наружу; это OpenGL-стиль). На экране (ось Y
    // вниз) такой обход выглядит как ЧАСовой, а Direct3D по умолчанию (FALSE)
    // считает передней именно часовую. С TRUE наружные грани отбраковались бы —
    // видны были бы «внутренности», а верх земли пропал бы вовсе.
    desc.FrontCounterClockwise = FALSE;
    desc.DepthClipEnable = TRUE;
    if (shadowPass) {
        // Один шаг D32 на округление; основной сдвиг приёмника — по нормали.
        desc.DepthBias = 1;
        // Часть запаса на склоне теперь даёт смещение приёмника по нормали.
        desc.SlopeScaledDepthBias = 2.5f;
        desc.DepthBiasClamp = 0.006f; // максимум 0,6% диапазона глубины
    }

    ID3D11RasterizerState* rawState = nullptr;
    DSIM_REQUIRE(device->CreateRasterizerState(&desc, &rawState));
    outState.Attach(rawState);
    return true;
}

} // namespace

bool Game::OnInit()
{
    // Флаги командной строки (читаем прямо из GetCommandLineW, прокидывать
    // аргументы через App незачем):
    //   --normals    — сразу включить визуализацию нормалей (как F2);
    //   --wireframe  — сразу включить wireframe (как F3);
    //   --blinn-phong — начать со старой модели освещения (как F4);
    //   --shadow-map — начать с карты глубины (как F5);
    //   --geometry-buffer — показать нормали и глубину (как F12);
    //   --no-ssao — начать с выключенным затенением (как O);
    //   --no-shadows — контрольный кадр без затенения;
    //   --no-ui — не показывать отладочную панель ImGui;
    //   --screenshot — слить GPU-кадр в frame.raw (тестовая утилита: см. ниже).
    const std::wstring commandLine = GetCommandLineW();
    debugNormals_ = commandLine.find(L"--normals") != std::wstring::npos;
    wireframe_ = commandLine.find(L"--wireframe") != std::wstring::npos;
    usePbr_ = commandLine.find(L"--blinn-phong") == std::wstring::npos;
    debugShadow_ = commandLine.find(L"--shadow-map") != std::wstring::npos;
    debugGeometry_ = commandLine.find(L"--geometry-buffer") != std::wstring::npos;
    ssaoEnabled_ = commandLine.find(L"--no-ssao") == std::wstring::npos;
    volumeEnabled_ = commandLine.find(L"--no-volumetrics") == std::wstring::npos;
    shadowsEnabled_ = commandLine.find(L"--no-shadows") == std::wstring::npos;
    spotShadows_ = commandLine.find(L"--no-spot-shadows") == std::wstring::npos;
    fxaaEnabled_ = commandLine.find(L"--no-fxaa") == std::wstring::npos;
    debugUiVisible_ = commandLine.find(L"--no-ui") == std::wstring::npos;
    startAtSber_ = commandLine.find(L"--sber") != std::wstring::npos;
    occlusion_ = commandLine.find(L"--no-occlusion") == std::wstring::npos;
    shadowReference_ = commandLine.find(L"--shadow-reference") != std::wstring::npos;
    const auto referenceArg = commandLine.find(L"--shadow-reference=");
    if (referenceArg != std::wstring::npos) {
        const wchar_t* begin = commandLine.c_str() + referenceArg + 19;
        wchar_t* end = nullptr;
        const float distance = std::wcstof(begin, &end);
        if (end != begin && std::isfinite(distance) && distance >= 0 && distance <= 300)
            shadowReferenceDistance_ = distance;
        else dsim::LogWrite(dsim::LogLevel::Warn, "Invalid --shadow-reference distance (expected 0..300)");
    }
    startAtAvenue_ = commandLine.find(L"--avenue") != std::wstring::npos;

    // --screenshot: тестовая утилита для программной проверки рендера.
    // На первом кадре сливает back buffer в frame.raw (16-байтовый заголовок
    // + RGBA8-строки); приложение продолжает работу. Используется
    // внешними скриптами-анализаторами пикселей (см. docs/PLAN.md, M2).
    screenshotRequested_ = commandLine.find(L"--screenshot") != std::wstring::npos;
    if (commandLine.find(L"--fixed-exposure") != std::wstring::npos) autoExposure_ = false;
    screenshotExit_ = screenshotRequested_ && commandLine.find(L"--screenshot-exit") != std::wstring::npos;
    shadowSeries_ = screenshotRequested_ && commandLine.find(L"--shadow-series") != std::wstring::npos;
    shadowSeriesMove_ = shadowSeries_ && commandLine.find(L"--shadow-series-move") != std::wstring::npos;
    captureUi_ = commandLine.find(L"--screenshot-ui") != std::wstring::npos;

    // Пользовательские настройки (M12): громкость и привязки клавиш. Нет
    // файла — остаются значения по умолчанию (стрелки, Пробел, R).
    LoadGameSettings(ExeDirectory() + L"settings.ini", settings_);

    dsim::LogWrite(dsim::LogLevel::Info,
                   usePbr_ ? "Lighting: PBR" : "Lighting: Blinn-Phong");

    profileTrees_ = commandLine.find(L"--profile-trees") != std::wstring::npos;
    profileSchool_ = commandLine.find(L"--profile-school") != std::wstring::npos;
    fullShadowGeometry_ = commandLine.find(L"--full-shadow-geometry") != std::wstring::npos;
    treeImpostors_ = commandLine.find(L"--no-tree-impostors") == std::wstring::npos;
    taaEnabled_ = commandLine.find(L"--no-taa") == std::wstring::npos;
    stableShadows_ = commandLine.find(L"--no-stabilize-shadows") == std::wstring::npos;
    contactShadows_ = commandLine.find(L"--no-contact-shadows") == std::wstring::npos;
    shadowPcf_ = commandLine.find(L"--no-shadow-pcf") == std::wstring::npos;
    temporalMaskDebug_ = commandLine.find(L"--temporal-mask-debug") != std::wstring::npos;
    profileView_ = commandLine.find(L"--profile-view-1440") != std::wstring::npos;
    profiling_ = profileView_ || profileTrees_ || profileSchool_ || commandLine.find(L"--profile-city") != std::wstring::npos;
    profileDrive_ = !profiling_ && commandLine.find(L"--profile-drive") != std::wstring::npos;
    profile1440_ = profileView_ || profileTrees_ || profileSchool_ ||
                   (profileDrive_ && commandLine.find(L"--profile-drive-1440") != std::wstring::npos) ||
                   (screenshotRequested_ && commandLine.find(L"--capture-1440") != std::wstring::npos);
    profileVsync_ = profile1440_ && commandLine.find(L"--profile-vsync") != std::wstring::npos;
    if (profile1440_) debugUiVisible_ = false;
    if (!InitGraphics()) {
        return false;
    }
    // ImGui-бэкенду нужно уже созданное устройство — инициализируем после графики.
    if (!InitDebugUI()) {
        return false;
    }
    if (!BuildScene() || (treeImpostors_ && !BakeTreeImpostors())) {
        return false;
    }
    if (profiling_ || profileDrive_) {
        if (route_.size() < 2) {
            dsim::LogWrite(dsim::LogLevel::Error, "City profile requires a boulevard");
            return false;
        }
        frameTimes_.reserve(4096);
    }
    profiler_.Init(device_);

    // Начальные позиции камер. Демо-сцена: орбитальная вращается вокруг
    // центра сцены, свободная стартует перед ней и смотрит от -Z к +Z.
    // В городе свободная камера смотрит по первому прямому участку бульвара.
    if (cityLoaded_) {
        orbitCamera_.SetTarget({ 0.0f, 0.0f, 0.0f });
        orbitCamera_.SetDistance(640.0f);
        orbitCamera_.Orbit(0.5f, 0.38f);
        if (simulation_ && !profiling_ && commandLine.find(L"--overview") == std::wstring::npos) {
            cameraMode_ = commandLine.find(L"--hood") != std::wstring::npos
                ? CameraMode::kHood : CameraMode::kChase;
            inspectCar_ = commandLine.find(L"--car-") != std::wstring::npos;
            if (commandLine.find(L"--car-view") != std::wstring::npos) lookAround_ = 0.95f;
            if (commandLine.find(L"--car-side") != std::wstring::npos) lookAround_ = DirectX::XM_PIDIV2;
            if (commandLine.find(L"--car-front") != std::wstring::npos) lookAround_ = 2.37f;
            if (commandLine.find(L"--car-face") != std::wstring::npos) lookAround_ = DirectX::XM_PI;
        }
        if (commandLine.find(L"--street") != std::wstring::npos) cameraMode_ = CameraMode::kFree;
        streetStart_ = freeCamera_;
        if (commandLine.find(L"--district") != std::wstring::npos)
            SetCityView({-8, 1180, -180}, 0.146f, -1.40f);
        if (commandLine.find(L"--courtyard") != std::wstring::npos)
            SetCityView({225, 7, 126}, 1.71f, -0.23f);
        if (commandLine.find(L"--panels") != std::wstring::npos)
            SetCityView({540, 4, 303}, -0.98f, 0.21f);
        if (commandLine.find(L"--arch") != std::wstring::npos)
            SetCityView({-15.1f, 2, 15}, 0.143f, 0.06f);
        if (commandLine.find(L"--ring") != std::wstring::npos)
            SetCityView({-547, 95, -484}, 0.22f, -0.80f);
        if (commandLine.find(L"--voskhod") != std::wstring::npos) {
            SetCityView({457, 5, -419}, -1.44f, 0);
        }
        if (commandLine.find(L"--bank-review") != std::wstring::npos)
            SetCityView({-114, 3, 5}, 0, 0.04f);
        if (commandLine.find(L"--tower-review") != std::wstring::npos)
            SetCityView({220, 16, 55}, -1.57f, 0.20f);
        if (commandLine.find(L"--magnit-review") != std::wstring::npos)
            SetCityView({220, 3, 70}, -1.57f, 0.02f);
        if (commandLine.find(L"--fasol") != std::wstring::npos) {
            SetCityView({-178, 2.2f, -194}, -1.18f, 0.02f);
        }
        if (commandLine.find(L"--kulibina") != std::wstring::npos) {
            SetCityView({-128, 2.7f, 22.7f}, 1.712f, -0.085f);
        }
        if (commandLine.find(L"--bend") != std::wstring::npos) {
            SetCityView({-137, 19, 3}, -0.68f, -0.82f);
        }
        if (commandLine.find(L"--parking") != std::wstring::npos) {
            SetCityView({-130, 9.5f, 18}, 0.91f, -0.54f);
        }
        if (commandLine.find(L"--shops") != std::wstring::npos) {
            SetCityView({-77, 3.1f, 13}, 1.16f, -0.02f);
        }
        if (commandLine.find(L"--facade") != std::wstring::npos) {
            SetCityView({-16, 5, 20}, 0.82f, 0.17f);
        }
        if (commandLine.find(L"--alley") != std::wstring::npos) {
            SetCityView({64, 1.35f, -21}, 1.37f, -0.07f);
        }
        if (commandLine.find(L"--trees") != std::wstring::npos) {
            SetCityView({63, 1.8f, -9}, 2.02f, 0.32f);
        }
        if (commandLine.find(L"--crossing") != std::wstring::npos) {
            SetCityView({75, 2.7f, -6.2f}, 1.712f, -0.085f);
        }
        if (profileSchool_)
            SetCityView({89.5f, 2.65f, -7.9f}, -3.003f, 0.016f); // фиксированный ракурс замера M24
        else if (commandLine.find(L"--school") != std::wstring::npos)
            SetCityView({87.1f, 2.55f, -6.9f}, -3.039f, -0.035f);
        if (commandLine.find(L"--gate") != std::wstring::npos)
            SetCityView({85.9f, 1.75f, -25}, -3.003f, 0.06f);
        if (commandLine.find(L"--mall") != std::wstring::npos)
            SetCityView({203, 2.35f, -41}, -2.05f, 0.075f);
        if (commandLine.find(L"--campus") != std::wstring::npos)
            SetCityView({158, 95, 29}, -2.84f, -0.74f);
        if (profileDrive_) cameraMode_ = CameraMode::kChase;
        clock_.running = !profiling_ && !profileDrive_ && !screenshotRequested_;
        // Режимы запуска сразу показывают установившуюся погоду.
        weather_.raining = commandLine.find(L"--rain") != std::wstring::npos;
        weather_.storm = weather_.raining ? 1.f : 0.f;
        weather_.wetness = weather_.raining || commandLine.find(L"--wet") != std::wstring::npos ? 1.f : 0.f;
        if (commandLine.find(L"--night") != std::wstring::npos) clock_.SetTimeOfDay(22);
        else if (commandLine.find(L"--sunset") != std::wstring::npos) clock_.SetTimeOfDay(17.6f);
        const auto sunArg = commandLine.find(L"--sun-hour=");
        if (sunArg != std::wstring::npos) {
            const wchar_t* begin = commandLine.c_str() + sunArg + 11;
            wchar_t* end = nullptr;
            const float hour = std::wcstof(begin, &end);
            if (end != begin && std::isfinite(hour) && hour >= 0 && hour <= 24) clock_.SetTimeOfDay(hour);
            else dsim::LogWrite(dsim::LogLevel::Warn, "Invalid --sun-hour (expected 0..24)");
        }
        if (simulation_ && !screenshotRequested_ && commandLine.find(L"--no-sound") == std::wstring::npos) {
            engineSound_.SetMasterVolume(settings_.masterVolume);
            engineSound_.Init();
        }
    } else {
        orbitCamera_.SetTarget({ 0.0f, 1.0f, 0.0f });
        freeCamera_.SetPosition({ 0.0f, 2.0f, -10.0f });
    }

    return true;
}

bool Game::InitGraphics()
{
    // --- 1. Устройство + swap chain (depth buffer создаётся внутри Device) ---
    dsim::gfx::DeviceConfig deviceConfig {};
    deviceConfig.window = MainWindow().Handle();
    deviceConfig.vsync = !profile1440_ || profileVsync_;
    // Буфер нужен и для переключения стабилизации теней без перезапуска.
    deviceConfig.temporalMask = true;
    if (profile1440_) {
        deviceConfig.width = 2560;
        deviceConfig.height = 1440;
    }
    // width/height = 0 -> Device сам возьмёт клиентскую область окна.
    if (!device_.Init(deviceConfig)) {
        return false;
    }
    if (!shadowHistory_.Init(device_)) return false;

    // --- 2. Шейдеры (компилируются fxc-ом на этапе сборки, см. CMakeLists) ---
    const std::wstring shaderDir = ExeDirectory() + L"shaders";
    if (!InitExposure(shaderDir)) return false;
    if (!temporalHistory_.Init(device_, shaderDir)) return false;
    if (!vertexShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\mesh.vert.cso")) {
        return false;
    }
    if (!pixelShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\mesh.frag.cso")) {
        return false;
    }
    if (!lightingPixelShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\lighting.frag.cso") ||
        !environmentShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\environment.frag.cso")) {
        return false;
    }
    if (!skyPixelShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\sky.frag.cso") ||
        !atmosphere_.Init(device_, shaderDir)) {
        return false;
    }
    if (!postPixelShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\post.frag.cso")) {
        return false;
    }
    if (!bloomExtractShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\bloom-extract.frag.cso") ||
        !bloomBlurShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\bloom-blur.frag.cso")) {
        return false;
    }
    if (!geometryDebugPixelShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\geometry-debug.frag.cso")) {
        return false;
    }
    if (!ssaoPixelShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\ssao.frag.cso")) {
        return false;
    }
    if (!rainVertexShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\rain.vert.cso") ||
        !rainPixelShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\rain.frag.cso")) return false;
    D3D11_BLEND_DESC blend {};
    auto& target = blend.RenderTarget[0];
    target.BlendEnable = TRUE;
    target.SrcBlend = D3D11_BLEND_SRC_ALPHA;
    target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    target.BlendOp = target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    target.SrcBlendAlpha = D3D11_BLEND_ZERO;
    target.DestBlendAlpha = D3D11_BLEND_ONE;
    target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ID3D11BlendState* rawBlend = nullptr;
    DSIM_REQUIRE(device_.D3DDevice()->CreateBlendState(&blend, &rawBlend));
    rainBlend_.Attach(rawBlend);
    if (!volumeShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\volume.frag.cso") ||
        !volumeResolveShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\volume-resolve.frag.cso"))
        return false;
    // Одинаковое смешивание для HDR и ambient: RGB источника + RGB цели × T.
    // Альфа цели сохраняется, для ambient шейдер отдаёт нулевой RGB.
    target.SrcBlend = D3D11_BLEND_ONE;
    target.DestBlend = D3D11_BLEND_SRC_ALPHA;
    DSIM_REQUIRE(device_.D3DDevice()->CreateBlendState(&blend, &rawBlend));
    volumeBlend_.Attach(rawBlend);
    if (!shadowVertexShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\shadow.vert.cso") ||
        !foliageShadow_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\foliage-shadow.frag.cso") ||
        !impostorVertex_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\impostor.vert.cso") ||
        !impostorPixel_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\impostor.frag.cso") ||
        !impostorShadow_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\impostor-shadow.frag.cso") ||
        !impostorBake_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\impostor-bake.frag.cso") ||
        !shadowDebugVertexShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\shadow-debug.vert.cso") ||
        !shadowDebugPixelShader_.LoadFromFile(device_.D3DDevice(), shaderDir + L"\\shadow-debug.frag.cso") ||
        !InitShadowMap()) {
        return false;
    }
    const std::wstring assetsDir = ExeDirectory() + L"assets\\";
    constexpr auto kAlbedoSpace = dsim::gfx::TextureColorSpace::kSrgb;
    if (!checkerTexture_.LoadFromFile(device_.D3DDevice(), device_.Context(),
                                      assetsDir + L"checker.png", kAlbedoSpace) ||
        !stripesTexture_.LoadFromFile(device_.D3DDevice(), device_.Context(),
                                      assetsDir + L"stripes.png", kAlbedoSpace)) {
        return false;
    }

    // --- 3. Input layout: связка MeshVertex и семантик mesh.vert.hlsl ---
    // Форматы и смещения обязаны совпадать с C++-структурой MeshVertex:
    // position(12) + normal(12) + uv(8) = 32 байта на вершину, без padding.
    // Отличие от M1: POSITION — это float3 (локальные координаты меша),
    // а не float4 SV_Position (клип-пространство): вершины больше не «готовы».
    // Слот 1 с шагом 1 продвигается при переходе к следующей копии меша.
    const auto instanceRow = [](const char* semantic, UINT index, UINT offset) {
        return D3D11_INPUT_ELEMENT_DESC{ semantic, index, DXGI_FORMAT_R32G32B32A32_FLOAT,
                                         1, offset, D3D11_INPUT_PER_INSTANCE_DATA, 1 };
    };
    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
          D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12,
          D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24,
          D3D11_INPUT_PER_VERTEX_DATA, 0 },
        instanceRow("WORLD", 0, 0), instanceRow("WORLD", 1, 16),
        instanceRow("WORLD", 2, 32), instanceRow("WORLD", 3, 48),
        instanceRow("NORMALROW", 0, 64), instanceRow("NORMALROW", 1, 80),
        instanceRow("NORMALROW", 2, 96), instanceRow("COLOR", 0, 128),
        instanceRow("MATERIAL", 0, 144), instanceRow("SURFACE", 0, 160),
        instanceRow("PREVWORLD", 0, 176), instanceRow("PREVWORLD", 1, 192),
        instanceRow("PREVWORLD", 2, 208), instanceRow("PREVWORLD", 3, 224),
    };
    if (!inputLayout_.Create(device_.D3DDevice(), elements, ARRAYSIZE(elements),
                             vertexShader_.Bytecode(), vertexShader_.BytecodeSize())) {
        return false;
    }

    // --- 4. Общие параметры кадра (b0) ---
    if (!frameConstants_.Create(device_.D3DDevice(), device_.Context(),
                                sizeof(FrameConstants)) ||
        !streetLightBuffer_.Create(device_.D3DDevice(), device_.Context(), sizeof(StreetLights))) {
        return false;
    }

    // --- 5. Состояния растеризатора: solid и wireframe (переключение F3) ---
    if (!CreateRasterizerState(device_.D3DDevice(), D3D11_FILL_SOLID,
                               rasterizerSolid_)) {
        return false;
    }
    if (!CreateRasterizerState(device_.D3DDevice(), D3D11_FILL_WIREFRAME,
                               rasterizerWireframe_)) {
        return false;
    }

    return true;
}

bool Game::InitExposure(const std::wstring& shaderDir)
{
    auto* device = device_.D3DDevice();
    if (!histogramShader_.LoadFromFile(device, shaderDir + L"\\histogram.comp.cso") ||
        !exposureShader_.LoadFromFile(device, shaderDir + L"\\exposure.comp.cso")) return false;

    // Представления удерживают буферы до завершения работы рендерера.
    constexpr UINT kBins = 256; // exposure.hlsli
    D3D11_BUFFER_DESC desc {};
    desc.ByteWidth = kBins * sizeof(UINT);
    desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    ID3D11Buffer* raw = nullptr;
    DSIM_REQUIRE(device->CreateBuffer(&desc, nullptr, &raw));
    dsim::ComPtr<ID3D11Buffer> histogram;
    histogram.Attach(raw);
    D3D11_UNORDERED_ACCESS_VIEW_DESC uav {};
    uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    uav.Format = DXGI_FORMAT_R32_UINT;
    uav.Buffer.NumElements = kBins;
    ID3D11UnorderedAccessView* output = nullptr;
    DSIM_REQUIRE(device->CreateUnorderedAccessView(histogram.Get(), &uav, &output));
    histogramUav_.Attach(output);

    desc.ByteWidth = sizeof(float);
    desc.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
    const float initial = 1;
    D3D11_SUBRESOURCE_DATA data {};
    data.pSysMem = &initial;
    DSIM_REQUIRE(device->CreateBuffer(&desc, &data, &raw));
    dsim::ComPtr<ID3D11Buffer> exposure;
    exposure.Attach(raw);
    uav.Format = DXGI_FORMAT_R32_FLOAT;
    uav.Buffer.NumElements = 1;
    DSIM_REQUIRE(device->CreateUnorderedAccessView(exposure.Get(), &uav, &output));
    exposureUav_.Attach(output);
    D3D11_SHADER_RESOURCE_VIEW_DESC srv {};
    srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    srv.Format = uav.Format;
    srv.Buffer.NumElements = 1;
    ID3D11ShaderResourceView* view = nullptr;
    DSIM_REQUIRE(device->CreateShaderResourceView(exposure.Get(), &srv, &view));
    exposureView_.Attach(view);
    return true;
}

bool Game::InitDebugUI()
{
    // Dear ImGui: глобальный контекст + два бэкенда — Win32 (ввод) и DX11 (вывод).
    // Порядок важен: DX11-бэкенду нужно уже созданное устройство (вызывается
    // из OnInit после InitGraphics).
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    // Не пишем imgui.ini рядом с exe: раскладка панели — часть отладочной
    // сессии, а не сохранённая конфигурация пользователя.
    io.IniFilename = nullptr;
    // Встроенному векторному шрифту ImGui не хватает кириллицы и стрелок
    // для меню (M12). Берём системный Segoe UI (есть в Win10/11); если не
    // нашёлся — откатываемся на встроенный. Диапазоны: латынь, кириллица,
    // стрелки ←↑→↓ (U+2190–2193).
    static const ImWchar kUiGlyphs[] = {
        0x0020, 0x00FF,
        0x0400, 0x045F,
        0x2190, 0x2193,
        0,
    };
    if (io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.0f, nullptr,
                                     kUiGlyphs) == nullptr) {
        io.Fonts->AddFontDefaultVector();
    }
    ImGui::StyleColorsDark();
    auto& style = ImGui::GetStyle();
    style.WindowRounding = 12;
    style.FrameRounding = 5;
    style.WindowPadding = {15, 13};
    style.ItemSpacing = {9, 6};
    style.Colors[ImGuiCol_WindowBg] = {0.034f, 0.066f, 0.091f, 0.95f};
    style.Colors[ImGuiCol_TitleBgActive] = {0.06f, 0.22f, 0.25f, 1};
    style.Colors[ImGuiCol_CheckMark] = {0.33f, 0.92f, 0.8f, 1};
    style.Colors[ImGuiCol_SliderGrab] = style.Colors[ImGuiCol_CheckMark];

    if (!ImGui_ImplWin32_Init(MainWindow().Handle())) {
        return false;
    }
    if (!ImGui_ImplDX11_Init(device_.D3DDevice(), device_.Context())) {
        return false;
    }

    // Сообщения окна сначала идут в ImGui (см. Window::SetMessageHandler).
    // Win32-обработчик возвращает ненулевой LRESULT только для IME-сообщений,
    // поэтому игра по-прежнему видит все события и сама решает, пропускать
    // ли их, по флагам io.WantCaptureMouse / io.WantCaptureKeyboard.
    MainWindow().SetMessageHandler(
        [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
            return ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam) != 0;
        });

    dsim::LogWrite(dsim::LogLevel::Info,
                   "Debug UI: Dear ImGui initialized (toggle: ` key)");
    return true;
}

bool Game::InitShadowMap()
{
    spotPass_.Init(device_.D3DDevice());
    // Одна текстура с двумя представлениями: DSV для записи
    // глубины, SRV для чтения в шейдере. Одновременно привязывать их нельзя.
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = dsim::kShadowSize;
    desc.Height = dsim::kShadowSize;
    desc.MipLevels = 1;
    desc.ArraySize = dsim::kCascadeCount;
    desc.Format = DXGI_FORMAT_R32_TYPELESS;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D* texture = nullptr;
    DSIM_REQUIRE(device_.D3DDevice()->CreateTexture2D(&desc, nullptr, &texture));
    shadowTexture_.Attach(texture);

    D3D11_DEPTH_STENCIL_VIEW_DESC depthDesc {};
    depthDesc.Format = DXGI_FORMAT_D32_FLOAT;
    depthDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
    depthDesc.Texture2DArray.ArraySize = 1;
    // Каждому проходу доступен для записи только свой слой.
    for (UINT i = 0; i < dsim::kCascadeCount; ++i) {
        depthDesc.Texture2DArray.FirstArraySlice = i;
        ID3D11DepthStencilView* depth = nullptr;
        DSIM_REQUIRE(device_.D3DDevice()->CreateDepthStencilView(texture, &depthDesc, &depth));
        shadowDepthViews_[i].Attach(depth);
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC resourceDesc {};
    resourceDesc.Format = DXGI_FORMAT_R32_FLOAT;
    resourceDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    resourceDesc.Texture2DArray.MipLevels = 1;
    resourceDesc.Texture2DArray.ArraySize = dsim::kCascadeCount;
    ID3D11ShaderResourceView* resource = nullptr;
    DSIM_REQUIRE(device_.D3DDevice()->CreateShaderResourceView(texture, &resourceDesc, &resource));
    shadowResourceView_.Attach(resource);

    // За краем карты глубина 1: луч ничем не перекрыт.
    D3D11_SAMPLER_DESC samplerDesc {};
    samplerDesc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    samplerDesc.AddressU = samplerDesc.AddressV = samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    for (float& channel : samplerDesc.BorderColor) channel = 1.0f;
    samplerDesc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    ID3D11SamplerState* sampler = nullptr;
    DSIM_REQUIRE(device_.D3DDevice()->CreateSamplerState(&samplerDesc, &sampler));
    shadowSampler_.Attach(sampler);
    CreateRasterizerState(device_.D3DDevice(), D3D11_FILL_SOLID, shadowRasterizer_, true);

    D3D11_DEPTH_STENCIL_DESC stateDesc {};
    stateDesc.DepthEnable = TRUE;
    stateDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    stateDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    ID3D11DepthStencilState* state = nullptr;
    DSIM_REQUIRE(device_.D3DDevice()->CreateDepthStencilState(&stateDesc, &state));
    shadowDepthState_.Attach(state);
    stateDesc.DepthEnable = FALSE;
    stateDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    state = nullptr;
    DSIM_REQUIRE(device_.D3DDevice()->CreateDepthStencilState(&stateDesc, &state));
    debugDepthState_.Attach(state);
    return true;
}

void Game::RenderShadowMap(const FrameConstants& frameConstants, bool spot)
{
    ID3D11DeviceContext* context = device_.Context();
    // Убираем SRV предыдущего кадра, прежде чем привязать тот же ресурс как DSV.
    ID3D11ShaderResourceView* empty = nullptr;
    context->PSSetShaderResources(spot ? dsim::SpotShadowPass::kSlot : 1, 1, &empty);
    context->OMSetDepthStencilState(shadowDepthState_.Get(), 0);

    D3D11_VIEWPORT viewport {};
    viewport.Width = viewport.Height = static_cast<float>(spot ? dsim::SpotShadowPass::kSize : dsim::kShadowSize);
    viewport.MaxDepth = 1.0f;
    context->RSSetViewports(1, &viewport);
    context->RSSetState(spot ? spotPass_.rasterizer.Get() : shadowRasterizer_.Get());
    context->IASetInputLayout(inputLayout_.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadowVertexShader_.Get(), nullptr, 0);
    context->PSSetShader(nullptr, nullptr, 0);

    ID3D11Buffer* frame = frameConstants_.Get();
    context->VSSetConstantBuffers(0, 1, &frame);
    FrameConstants lightFrame {};
    context->PSSetConstantBuffers(0, 1, &frame);
    lightFrame.wind = frameConstants.wind;
    lightFrame.toLight = frameConstants.toLight;
    lightFrame.debugMode = -1.f; // Вид со стороны источника света.
    const auto count = spot ? spotPass_.count : dsim::kCascadeCount;
    for (std::size_t i = 0; i < count; ++i) {
        auto* depth = spot ? spotPass_.depth[i].Get() : shadowDepthViews_[i].Get();
        context->OMSetRenderTargets(0, nullptr, depth);
        context->ClearDepthStencilView(depth, D3D11_CLEAR_DEPTH, 1.0f, 0);
        lightFrame.viewProj = spot ? spotPass_.matrices[i] : frameConstants.lightViewProj[i];
        frameConstants_.Update(&lightFrame, sizeof(lightFrame));
        constexpr std::size_t kFirstCoarseCascade = 2;
        DrawInstances(lightFrame.viewProj, true, shadowStats_, false,
                      spot || (i >= kFirstCoarseCascade && !fullShadowGeometry_),
                      spot ? &spotPass_.positions[i] : nullptr);
        constexpr std::array kCascades {Pass::kNear, Pass::kMiddle, Pass::kDistant, Pass::kFar};
        static_assert(kCascades.size() == dsim::kCascadeCount);
        if (measureFrame_ && !spot) profiler_.Mark(kCascades[i]);
    }
    context->OMSetRenderTargets(0, nullptr, nullptr);
}

bool Game::BuildScene()
{
    // M8: сначала пробуем квартал города — данные OpenStreetMap в
    // assets/city/block.json (готовит tools/osm_to_block.py, лицензия ODbL).
    // Если файла нет или он битый — откатываемся на демо-сцену: приложение
    // остаётся запускаемым даже без данных города.
    const std::wstring cityPath = ExeDirectory() + L"assets\\city\\block.json";
    dsim::CityBlock block;
    bool built = false;
    if (dsim::LoadCityBlock(cityPath, block)) {
        cityLoaded_ = true;
        cityCopyright_ = block.copyright;
        built = BuildCityScene(block);
    } else {
        built = BuildDemoScene();
    }
    if (!built) {
        return false;
    }

    if (simulation_) InitCarReflections();
    if (!InitInstances()) {
        return false;
    }

    dsim::LogWrite(dsim::LogLevel::Info,
                   std::format("Scene built: {} meshes, {} render objects",
                               meshes_.size(), renderObjects_.size()));
    return true;
}

const dsim::Mesh* Game::AddMesh(std::unique_ptr<dsim::Mesh> mesh)
{
    // Хелпер для BuildCityScene/BuildDemoScene: загрузить меш на GPU,
    // запомнить в meshes_, вернуть указатель. Владение — за meshes_;
    // рендер-объекты хранят невладеющие указатели.
    if (mesh == nullptr || !mesh->Upload(device_.D3DDevice())) {
        return nullptr;
    }
    meshes_.push_back(std::move(mesh));
    return meshes_.back().get();
}

// Только квадратные DDS DX10 из pack_facades.py. BC5 и BC7 занимают 16 байт на блок.
static bool LoadWallArray(ID3D11Device* device, const std::wstring& directory,
                          const wchar_t* suffix, DXGI_FORMAT format,
                          dsim::ComPtr<ID3D11ShaderResourceView>& result)
{
    constexpr const wchar_t* kNames[] = {L"panel_aggregate", L"brick_silicate", L"brick_ochre",
                                         L"plaster_worn", L"plinth_concrete"};
    constexpr UINT kSize = 2048, kLevels = 12, kLayers = std::size(kNames);
    std::array<D3D11_SUBRESOURCE_DATA, kLevels * kLayers> data {};
    std::array<std::vector<char>, kLevels * kLayers> bytes;
    for (UINT i = 0; i < kLayers; ++i) {
        const auto path = directory + L"facade_" + kNames[i] + suffix;
        std::ifstream file(path.c_str(), std::ios::binary);
        UINT header[37] {};
        if (!file.read(reinterpret_cast<char*>(header), sizeof(header)) ||
            header[0] != 0x20534444 || header[21] != 0x30315844 || header[32] != static_cast<UINT>(format) ||
            header[3] != kSize || header[4] != kSize || header[7] != kLevels ||
            header[33] != D3D11_RESOURCE_DIMENSION_TEXTURE2D || header[35] != 1) {
            dsim::LogWrite(dsim::LogLevel::Error, "Invalid facade DDS: " + dsim::ToUtf8(path));
            return false;
        }
        for (UINT mip = 0; mip < kLevels; ++mip) {
            const UINT index = D3D11CalcSubresource(mip, i, kLevels);
            const UINT blocks = ((kSize >> mip) + 3) / 4;
            auto& buffer = bytes[index];
            buffer.resize(blocks * blocks * 16);
            if (!file.read(buffer.data(), buffer.size())) return false;
            data[index] = {buffer.data(), blocks * 16, 0};
        }
    }
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = desc.Height = kSize;
    desc.MipLevels = kLevels;
    desc.ArraySize = kLayers;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D* raw = nullptr;
    DSIM_REQUIRE(device->CreateTexture2D(&desc, data.data(), &raw));
    dsim::ComPtr<ID3D11Texture2D> texture;
    texture.Attach(raw);
    ID3D11ShaderResourceView* view = nullptr;
    DSIM_REQUIRE(device->CreateShaderResourceView(texture.Get(), nullptr, &view));
    result.Attach(view);
    return true;
}

bool Game::BuildCityScene(dsim::CityBlock& block)
{
    using dsim::Surface;
    dsim::gfx::PixelShader detailShader;
    if (!detailShader.LoadFromFile(device_.D3DDevice(), ExeDirectory() + L"shaders\\city-detail.frag.cso") ||
        !cityDetail_.BakeDetailMap(device_.D3DDevice(), device_.Context(),
                                   shadowDebugVertexShader_.Get(), detailShader.Get())) return false;
    // Порядок соответствует t12–t23 в surface.hlsli. Только цвет хранится в sRGB.
    using dsim::gfx::TextureColorSpace;
    if (!sprig_.LoadFromFile(device_.D3DDevice(), device_.Context(),
            ExeDirectory() + L"assets\\city\\vegetation\\sprig.png", TextureColorSpace::kLinear)) return false;
    if (!sprigDetail_.LoadFromFile(device_.D3DDevice(), device_.Context(),
            ExeDirectory() + L"assets\\city\\vegetation\\sprig-detail.png", TextureColorSpace::kLinear)) return false;
    constexpr const wchar_t* kGround[] = {L"clean_asphalt", L"rough_concrete",
                                         L"sparse_grass", L"brown_mud_dry"};
    constexpr const wchar_t* kMaps[] = {L"_diff", L"_nor_dx", L"_arm"};
    static_assert(std::size(kGround) * std::size(kMaps) == std::tuple_size_v<decltype(groundMaps_)>);
    const auto directory = ExeDirectory() + L"assets\\city\\ground\\";
    for (size_t i = 0; i < groundMaps_.size(); ++i) {
        const auto channel = i % std::size(kMaps);
        const auto path = directory + kGround[i / std::size(kMaps)] + kMaps[channel] + L"_1k.jpg";
        const auto space = channel == 0 ? TextureColorSpace::kSrgb : TextureColorSpace::kLinear;
        if (!groundMaps_[i].LoadFromFile(device_.D3DDevice(), device_.Context(), path, space))
            return false;
    }
    const auto walls = ExeDirectory() + L"assets\\city\\materials\\facades\\";
    auto* gpu = device_.D3DDevice();
    if (!LoadWallArray(gpu, walls, L"_albedo.dds", DXGI_FORMAT_BC7_UNORM_SRGB, wallMaps_[0]) ||
        !LoadWallArray(gpu, walls, L"_normal.dds", DXGI_FORMAT_BC5_UNORM, wallMaps_[1]) ||
        !LoadWallArray(gpu, walls, L"_arm.dds", DXGI_FORMAT_BC7_UNORM, wallMaps_[2])) return false;
    D3D11_SAMPLER_DESC wallDesc {};
    wallDesc.Filter = D3D11_FILTER_ANISOTROPIC;
    wallDesc.AddressU = wallDesc.AddressV = wallDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    wallDesc.MaxAnisotropy = 16;
    wallDesc.MaxLOD = D3D11_FLOAT32_MAX;
    wallDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    ID3D11SamplerState* wallState = nullptr;
    DSIM_REQUIRE(gpu->CreateSamplerState(&wallDesc, &wallState));
    wallSampler_.Attach(wallState);
    // Разделяем покрытия на несколько сантиметров против мерцания D24.
    constexpr float kGroundY = 0.0f;
    constexpr float kParkY = 0.035f;
    constexpr float kBandstandY = 0.45f;
    constexpr float kPathY = 0.07f;
    constexpr float kBoulevardY = 0.11f;

    // Габариты квартала из meta.bounds: minX, minZ, maxX, maxZ (метры).
    const float minX = block.bounds.x;
    const float minZ = block.bounds.y;
    const float maxX = block.bounds.z;
    const float maxZ = block.bounds.w;
    const float width = maxX - minX;
    const float depth = maxZ - minZ;
    const float centerX = (minX + maxX) * 0.5f;
    const float centerZ = (minZ + maxZ) * 0.5f;

    // Земля: запас по краям для зданий, пересекающих границу выборки.
    const dsim::Mesh* ground = AddMesh(dsim::MeshFactory::CreatePlane());
    if (ground == nullptr) {
        return false;
    }
    renderObjects_.push_back({ ground,
        DirectX::XMMatrixScaling(width + 1200.0f, 1.0f, depth + 1200.0f) *
            DirectX::XMMatrixTranslation(centerX, kGroundY, centerZ),
        { Surface::kGrass, { 0.24f, 0.31f, 0.145f, 1.0f } } });

    const auto* box = AddMesh(dsim::MeshFactory::CreateCube());
    if (!box) return false;
    // --- 2. Зелёные зоны: парки и эстрада ---
    for (const dsim::CityGreenArea& area : block.greenAreas) {
        const bool bandstand = area.kind == "bandstand";
        auto mesh = bandstand ? dsim::MeshFactory::CreatePrism(area.polygon, kBandstandY)
                              : dsim::MeshFactory::CreateFlatPolygon(area.polygon, kParkY);
        const dsim::Mesh* polygon = AddMesh(std::move(mesh));
        if (polygon == nullptr) {
            dsim::LogWrite(dsim::LogLevel::Warn,
                           "City: green area mesh failed, skipped");
            continue;
        }
        // Трава против дерева эстрады.
        const DirectX::XMFLOAT4 color = bandstand
            ? DirectX::XMFLOAT4{ 0.52f, 0.40f, 0.28f, 1.0f }
            : DirectX::XMFLOAT4{ 0.24f, 0.44f, 0.20f, 1.0f };
        renderObjects_.push_back({ polygon, DirectX::XMMatrixIdentity(),
            { bandstand ? Surface::kSolid : Surface::kGrass, color } });
        if (bandstand) AddStage(area, box, kBandstandY);
    }

    // --- 3. Дорожки: узкие ленты (тротуары, пешеходные зоны, ступени) ---
    constexpr float kPathWidth = 3.0f;
    constexpr float kFringe = 0.24f; // Полоса грунта с каждой стороны плитки.
    constexpr float kRibbonWidth = kPathWidth + 2 * kFringe;
    for (const dsim::CityPolyline& path : block.paths) {
        auto mesh = dsim::MeshFactory::CreateRibbon(path.points, kRibbonWidth, kPathY);
        const dsim::Mesh* ribbon = AddMesh(std::move(mesh));
        if (ribbon == nullptr) {
            dsim::LogWrite(dsim::LogLevel::Warn, "City: path mesh failed, skipped");
            continue;
        }
        renderObjects_.push_back({ ribbon, DirectX::XMMatrixIdentity(),
            { Surface::kPaving, { kRibbonWidth, kFringe, 0, 1 } } });
    }

    // Поперечник: 2 полосы по 3,5 м, обочины и тротуары (см. mesh.frag).
    std::vector<const dsim::Mesh*> roads;
    for (auto& boulevard : block.boulevards) {
        if (boulevard.points.size() < 2) {
            continue;
        }
        // Узел 4 в block.json — поворот у Сбербанка. Сам маршрут сохраняем целиком.
        const size_t first = startAtSber_ && boulevard.points.size() > 5 ? 4 : 0;
        const auto start = boulevard.points[first];
        const auto next = boulevard.points[first + 1];
        boulevard.points = dsim::MeshFactory::RoundCorners(boulevard.points);
        route_ = boulevard.points;
        // У банка ставим машину за концом дуги, камера не пересекает бордюр.
        const float advance = first == 0 ? 0.f : 14.f / std::hypot(next.x - start.x, next.y - start.y);
        freeCamera_.SetPosition({ std::lerp(start.x, next.x, advance), kBoulevardY + 2.2f,
                                  std::lerp(start.y, next.y, advance) });
        freeCamera_.Look(std::atan2(next.x - start.x, next.y - start.y), -0.035f);
        const auto accesses = BoulevardAccesses(route_, block.roads);
        auto mesh = dsim::MeshFactory::CreateBoulevard(route_, kBoulevardY, accesses);
        const dsim::Mesh* ribbon = AddMesh(std::move(mesh));
        if (ribbon == nullptr) {
            dsim::LogWrite(dsim::LogLevel::Warn,
                           "City: boulevard mesh failed, skipped");
            continue;
        }
        roads.push_back(ribbon);
        renderObjects_.push_back({ ribbon, DirectX::XMMatrixIdentity(),
            { Surface::kRoad, { 0.095f, 0.104f, 0.115f, 1.0f } } });
    }

    for (const auto& path : block.paths) mapPaths_.push_back(path.points);
    // Машина на правой полосе, в 8 м от начала, чтобы за ней поместилась камера.
    if (route_.size() >= 2 && !profiling_) {
        roadY_ = kBoulevardY;
        // Кольцевой буфер коротких полос. До первого использования дальность
        // отрицательная: экземпляр пропускаем даже при отключённом отсечении.
        constexpr int kMarkCount = 256;
        for (int i = 0; i < kMarkCount; ++i) {
            renderObjects_.push_back({ground, DirectX::XMMatrixIdentity(),
                {Surface::kSkid, {0.037f, 0.039f, 0.042f, 1}}, -1.f});
        }
        // Правая полоса Дзержинского перед Революционной.
        if (startAtAvenue_) {
            freeCamera_.SetPosition({536.f, 2.3f, 428.5f});
            freeCamera_.Look(1.716f - freeCamera_.GetYaw(), -0.035f - freeCamera_.GetPitch());
        }
        const float yaw = freeCamera_.GetYaw();
        const float dx = std::sin(yaw), dz = std::cos(yaw);
        constexpr float kLaneCenter = 1.75f;
        const auto origin = freeCamera_.GetPosition();
        // Контрольный кадр: дальше по прямой от банка, рядом с фонарём.
        const float advance = shadowReference_ && startAtSber_ ? shadowReferenceDistance_ : 8.f;
        const DirectX::XMFLOAT3 start {origin.x + advance * dx + kLaneCenter * dz, startAtAvenue_ ? kStreetY : kBoulevardY,
                                       origin.z + advance * dz - kLaneCenter * dx};
        simulation_ = std::make_unique<dsim::DriveSimulation>();
        if (!simulation_->Init(start, yaw, kGroundY) || !BuildCar()) {
            dsim::LogWrite(dsim::LogLevel::Error, "Car initialization failed");
            return false;
        }
        for (const auto* road : roads) {
            std::vector<DirectX::XMFLOAT3> positions;
            positions.reserve(road->GetVertexCount());
            for (const auto& vertex : road->GetVertices()) positions.push_back(vertex.position);
            if (!simulation_->AddRoad(positions, road->GetIndices())) return false;
        }
        simulation_->Reset();
    }

    if (!BuildRoadNetwork(block, box)) return false;

    // --- 5. Здания: общая коробка для прямоугольников, уникальные призмы для остальных ---
    // Для небольших магазинов без измеренной высоты предполагаем один этаж.
    uint32_t buildingIndex = 0;
    unsigned boxCount = 0;
    for (const dsim::CityBuilding& building : block.buildings) {
        // Эстрада размечена и как здание, и как площадка с тем же OSM ID.
        if (std::any_of(block.greenAreas.begin(), block.greenAreas.end(), [&](const auto& area) {
                return area.id && area.id == building.id && area.kind == "bandstand";
            })) {
            continue;
        }
        const auto& ring = building.footprint;
        float twiceArea = 0;
        for (size_t i = 0; i < ring.size(); ++i) {
            const auto a = ring[i], b = ring[(i + 1) % ring.size()];
            twiceArea += a.x * b.y - a.y * b.x;
        }
        // Если высота не указана, используем этажность похожих объектов
        // квартала. Небольшие киоски и подстанции обычно одноэтажные.
        const bool pavilion = building.id == 168318433 || building.id == 168318434;
        const bool utility = building.kind == "service" || building.kind == "garages";
        const float footprintArea = std::abs(twiceArea) / 2;
        float height = building.height;
        if (height <= 0) {
            if (pavilion) height = 3.6f;
            else if (utility || footprintArea < 300 || building.name == "Магнит") height = 3;
            else if (building.kind == "kindergarten" || building.kind == "commercial" ||
                     building.kind == "retail" || footprintArea < 1000) height = 6;
            else if (building.kind == "school") height = 12;
            else height = block.defaultBuildingHeight;
        }
        const bool school = building.id == kGymnasium35 && ring.size() == 12;
        const bool mall = building.id == kMall15 && ring.size() == 8;
        if (school) height = kSchoolFront;
        if (mall) height = kMallHeight;
        // Высота центрального объёма банка по фотографиям выше указанной в OSM.
        if (building.id == 168318222) height = 4.5f;
        const dsim::Mesh* prism = nullptr;
        auto world = DirectX::XMMatrixIdentity();
        if (ring.size() == 4) {
            // Сохраняем обе оси OSM, включая небольшой перекос. Если четвёртая
            // точка не замыкает параллелограмм с точностью 5 см, оставляем призму.
            const auto a = ring[0], b = ring[1], c = ring[2], d = ring[3];
            const float dx = b.x - a.x, dz = b.y - a.y;
            const float ux = d.x - a.x, uz = d.y - a.y;
            const float area = dx * uz - dz * ux;
            if (std::abs(area) > 0.01f && std::hypot(b.x + ux - c.x, b.y + uz - c.y) < 0.05f) {
                // Положительный определитель сохраняет лицевые стороны треугольников.
                const float sign = area > 0 ? 1.0f : -1.0f;
                world = DirectX::XMMatrixSet(dx, 0, dz, 0, 0, height, 0, 0,
                    ux * sign, 0, uz * sign, 0, (a.x + c.x) / 2, height / 2, (a.y + c.y) / 2, 1);
                prism = box;
                ++boxCount;
            }
        }
        if (!prism) {
            auto shell = dsim::MeshFactory::CreatePrism(ring, height);
            if (shell) {
                // У CreatePrism в начале идут квады стен. На каждом ребре
                // даём шейдеру ровно столько модулей, сколько у объёмных рам.
                auto& vertices = shell->GetVertices();
                for (size_t j = 0; j + 3 < vertices.size() && vertices[j].normal.y == 0; j += 4) {
                    const auto a = vertices[j].position, b = vertices[j + 1].position;
                    const float length = std::hypot(b.x - a.x, b.z - a.z);
                    vertices[j].uv.x = vertices[j + 3].uv.x = 0;
                    vertices[j + 1].uv.x = vertices[j + 2].uv.x = 3.2f * FacadeBays(length) / 8;
                }
            }
            prism = AddMesh(std::move(shell));
        }
        if (prism == nullptr) {
            dsim::LogWrite(dsim::LogLevel::Warn,
                           std::format("City: building #{} mesh failed, skipped",
                                       buildingIndex));
            ++buildingIndex;
            continue;
        }
        // Палитра панельных домов, школ и торговых зданий в линейном RGB.
        constexpr DirectX::XMFLOAT4 kPanels[] = {
            {0.72f, 0.62f, 0.48f, 1}, {0.63f, 0.67f, 0.68f, 1},
            {0.72f, 0.49f, 0.35f, 1}, {0.74f, 0.73f, 0.66f, 1} };
        auto color = kPanels[building.id % std::size(kPanels)];
        const bool shop = building.kind == "retail" || building.kind == "commercial"
                       || building.name == "Магнит" || building.name == "Сбербанк";
        if (building.kind == "school") color = {0.69f, 0.37f, 0.21f, 1};
        if (building.kind == "kindergarten") color = {0.86f, 0.68f, 0.27f, 1};
        if (building.kind == "hospital") color = {0.47f, 0.72f, 0.66f, 1};
        auto surface = shop ? Surface::kShop : Surface::kFacade;
        if (utility) {
            surface = Surface::kUtility;
            color = building.material == "brick" ? DirectX::XMFLOAT4{0.52f, 0.21f, 0.11f, 1}
                                                  : DirectX::XMFLOAT4{0.45f, 0.43f, 0.38f, 0};
        }
        if (building.series == "II-60") color = {0.64f, 0.64f, 0.60f, 1};
        if (building.id == 125747318 || building.id == 125747337) color = {0.60f, 0.61f, 0.63f, 1};
        if (building.id == 125747319) {
            surface = Surface::kUtility;
            color = {0.71f, 0.72f, 0.70f, 0};
        }
        if (building.id == 168318222 || building.id == 412281240 || building.id == 412277092) {
            surface = Surface::kUtility;
            color = building.id == 412281240 ? DirectX::XMFLOAT4{0.83f, 0.83f, 0.80f, 0}
                                              : DirectX::XMFLOAT4{0.65f, 0.67f, 0.66f, 0};
        }
        if (building.id == 1764948 || pavilion || (!utility && !shop && building.material == "brick")) {
            surface = pavilion ? Surface::kBrickShop : Surface::kBrick;
            color = {0.58f, 0.56f, 0.51f, 1};
        }
        if (building.id == 1764948)
            color = {0.42f, 0.16f, 0.08f, 1}; // отдельная красная кирпичная палитра 6А
        if (building.id == 125759484) {
            surface = Surface::kBrick;
            color = {0.56f, 0.28f, 0.19f, 1};
        }
        if (school || mall) {
            // Ленты остекления имеют свой шаг, поэтому базовая стена без окон.
            surface = Surface::kUtility;
            color = school ? DirectX::XMFLOAT4{0.65f, 0.68f, 0.71f, 0}
                           : DirectX::XMFLOAT4{0.56f, 0.45f, 0.33f, 0};
            if (school) {
                const std::vector<DirectX::XMFLOAT2> rear {ring[2], ring[3], ring[4], ring[5]};
                const auto* upper = AddMesh(dsim::MeshFactory::CreatePrism(rear, kSchoolRear-kSchoolFront));
                if (!upper) return false;
                renderObjects_.push_back({upper, DirectX::XMMatrixTranslation(0, kSchoolFront, 0),
                                          {surface, color}});
            }
        }
        // Альфа оболочки: высота в дециметрах и 8 бит ID. Знак сохраняет
        // признак кирпича у kUtility; отдельные детали оставляют прежние 0/1.
        const float facadeCode = std::round(height * 10.f) * 256.f
                               + static_cast<float>(building.id & 255);
        color.w = color.w > 0 ? facadeCode : -facadeCode;
        renderObjects_.push_back({ prism, world, {surface, color} });
        // Только жилые корпуса с глухой оболочкой. Кулибина, 6А имеет сквозные арки.
        constexpr uint64_t kArchHouse = 1764948;
        constexpr float kMinHeight = 9, kMinLength = 15, kInset = 0.75f;
        if (height >= kMinHeight && building.id != kArchHouse && !pavilion && !shop &&
            (building.kind == "apartments" || building.kind == "residential")) {
            for (size_t i = 0; i < ring.size(); ++i) {
                auto a = ring[i], b = ring[(i + 1) % ring.size()];
                if (twiceArea < 0) std::swap(a, b); // интерьер слева от ребра
                const float length = std::hypot(b.x - a.x, b.y - a.y);
                if (length < kMinLength) continue;
                const float dx = (b.x - a.x) * kInset / length, dz = (b.y - a.y) * kInset / length;
                a.x += dx; a.y += dz;
                b.x -= dx; b.y -= dz;
                const float top = height - kInset;
                walls_.push_back({a, b, top, {{(a.x+b.x)/2, top/2, (a.y+b.y)/2},
                                             {std::abs(b.x-a.x)/2, top/2, std::abs(b.y-a.y)/2}}});
            }
        }
        if (!AddBuildingDetails(building, height, box)) return false;
        if (simulation_ && !simulation_->AddBuilding(ring, height)) {
            dsim::LogWrite(dsim::LogLevel::Error, "PhysX: failed to create building walls");
            return false;
        }
        ++buildingIndex;
    }

    // --- 6. Озеленение и уличная мебель ---
    dsim::LogWrite(dsim::LogLevel::Info, std::format("Instanced building shells: {}", boxCount));
    if (!AddStreetDetails(block, box, roads) || !AddCrossing(box, kBoulevardY)) return false;

    dsim::LogWrite(dsim::LogLevel::Info, std::format(
        "City: {} buildings (including stage), {} green areas, {} boulevards, "
        "{} paths, {} benches",
        block.buildings.size(), block.greenAreas.size(),
        block.boulevards.size(), block.paths.size(), block.benches.size()));
    return true;
}

bool Game::BuildDemoScene()
{
    // --- 1. Земля: пять повторений исходной площадки 40×40 по каждой оси ---
    // Увеличиваем UV вместе с площадкой, чтобы клетки сохранили свой размер.
    constexpr float kGroundRepeats = 5.0f;
    constexpr float kGroundSide = 40.0f * kGroundRepeats;
    auto groundMesh = dsim::MeshFactory::CreatePlane();
    for (auto& vertex : groundMesh->GetVertices()) {
        vertex.uv.x *= kGroundRepeats;
        vertex.uv.y *= kGroundRepeats;
    }
    const dsim::Mesh* ground = AddMesh(std::move(groundMesh));
    if (ground == nullptr) {
        return false;
    }

    renderObjects_.push_back({ ground,
        DirectX::XMMatrixScaling(kGroundSide, 1.0f, kGroundSide),
        { checkerTexture_, { 0.30f, 0.32f, 0.35f, 1.0f }, 0.0f, 16.0f,
          { .roughness = 0.95f } } });

    // --- 2. Кубы: ОДИН меш — НЕСКОЛЬКО рендер-объектов ---
    // Разные матрицы мира и материалы при одной геометрии. Это и есть разделение
    // «Mesh = геометрия в видеопамяти (гружается один раз)» и
    // «RenderObject = экземпляр в сцене (трансформация + материал)».
    const dsim::Mesh* cube = AddMesh(dsim::MeshFactory::CreateCube());
    if (cube == nullptr) {
        return false;
    }

    renderObjects_.push_back({ cube,
        MakeWorld({ 0.0f, 1.0f, 0.0f }, 2.0f), // большой центральный куб
        { stripesTexture_, { 0.85f, 0.30f, 0.25f, 1.0f } } });
    renderObjects_.push_back({ cube,
        MakeWorld({ 3.5f, 0.5f, -2.0f }, 1.0f),
        { checkerTexture_, { 0.25f, 0.75f, 0.35f, 1.0f } } });
    renderObjects_.push_back({ cube,
        MakeWorld({ -3.5f, 0.75f, 1.5f }, 1.5f),
        // Непрозрачная заглушка стекла: цвет и резкий блик, без прозрачности.
        { stripesTexture_, { 0.30f, 0.65f, 0.80f, 1.0f }, 0.65f, 96.0f,
          { .roughness = 0.16f } } });

    // --- 3. Сфера (радиус 0.5 -> масштаб 2.0 -> радиус 1.0) ---
    const dsim::Mesh* sphere = AddMesh(dsim::MeshFactory::CreateSphere());
    if (sphere == nullptr) {
        return false;
    }
    // Жёлтый металл: базовый цвет задаёт оттенок отражения.
    renderObjects_.push_back({ sphere,
        MakeWorld({ 2.0f, 1.0f, 3.0f }, 2.0f),
        { checkerTexture_, { 0.90f, 0.80f, 0.30f, 1.0f }, 0.9f, 16.0f,
          { .metallic = 1.0f, .roughness = 0.32f } } });

    // Тот же меш, растянутый по X. Полуоси 1.2, 0.65, 0.8; низ касается земли.
    // На наклонных участках по F2 хорошо видно действие матрицы нормалей.
    renderObjects_.push_back({ sphere,
        DirectX::XMMatrixScaling(2.4f, 1.3f, 1.6f) *
            DirectX::XMMatrixTranslation(-1.85f, 0.65f, 3.8f),
        { stripesTexture_, { 0.15f, 0.70f, 0.78f, 1.0f }, 0.65f, 64.0f,
          { .roughness = 0.25f } } }); // глянцевый пластик

    // --- 4. Куб ИЗ ФАЙЛА: демонстрация конвейера .dsmesh ---
    // Сгенерировали -> сохранили на диск -> прочитали обратно -> в сцену.
    // В реальном проекте файл готовил бы экспортёр из Blender; здесь делаем
    // так, чтобы формат работал end-to-end (см. формат в MeshIO.h).
    const std::wstring assetsDir = ExeDirectory() + L"assets";
    CreateDirectoryW(assetsDir.c_str(), nullptr); // если уже есть — ок, игнорируем
    const std::wstring cubePath = assetsDir + L"\\cube.dsmesh";

    bool fileCubeAdded = false;
    std::unique_ptr<dsim::Mesh> factoryCube = dsim::MeshFactory::CreateCube();
    if (factoryCube != nullptr && dsim::MeshIO::Save(cubePath, *factoryCube)) {
        std::unique_ptr<dsim::Mesh> fileCube = dsim::MeshIO::Load(cubePath);
        if (fileCube != nullptr) {
            const dsim::Mesh* loaded = AddMesh(std::move(fileCube));
            if (loaded != nullptr) {
                renderObjects_.push_back({ loaded,
                    MakeWorld({ -3.0f, 0.5f, -3.0f }, 1.0f),
                    // Полосатая текстура условно изображает волокна дерева.
                    { stripesTexture_, { 0.55f, 0.25f, 0.09f, 1.0f }, 0.08f, 16.0f,
                      { .roughness = 0.85f } } });
                fileCubeAdded = true;
            }
        }
    }
    if (!fileCubeAdded) {
        // Не фатально: сцена остаётся рабочей, но конвейер .dsmesh не показан.
        dsim::LogWrite(dsim::LogLevel::Warn,
                       "Scene: .dsmesh round-trip failed, file cube skipped");
    }

    // --- 5. Два ряда блоков для проверки теней на разных расстояниях ---
    // Раздвигаем дальние пары, чтобы с исходной камеры их не скрывали ближние.
    struct Row
    {
        float z;
        float halfSpacing;
        float width;
        float height;
    };
    constexpr Row kRows[] = {
        { -2.0f, 8.0f, 1.0f, 2.0f },
        { -9.0f, 9.0f, 1.5f, 3.0f },
        { -17.0f, 10.0f, 1.8f, 2.5f },
        { -27.0f, 11.0f, 2.0f, 4.0f },
        { -41.0f, 12.0f, 2.5f, 5.0f },
        { -60.0f, 13.0f, 3.0f, 6.0f },
        { -83.0f, 14.0f, 3.5f, 7.0f },
    };
    for (const Row& row : kRows) {
        for (float side : { -1.0f, 1.0f }) {
            const DirectX::XMFLOAT4 color = side > 0.0f
                ? DirectX::XMFLOAT4{ 0.85f, 0.42f, 0.14f, 1.0f }
                : DirectX::XMFLOAT4{ 0.18f, 0.48f, 0.76f, 1.0f };
            const auto world = DirectX::XMMatrixScaling(row.width, row.height, row.width) *
                DirectX::XMMatrixTranslation(side * row.halfSpacing, row.height * 0.5f, row.z);
            renderObjects_.push_back({ cube, world, { stripesTexture_, color } });
        }
    }

    return true;
}

void Game::SetCityView(const DirectX::XMFLOAT3& eye, float yaw, float pitch)
{
    freeCamera_.SetPosition(eye);
    freeCamera_.Look(yaw - freeCamera_.GetYaw(), pitch - freeCamera_.GetPitch());
    cameraMode_ = CameraMode::kFree;
}

void Game::HandleCameraInput(float deltaTime)
{
    // --- Взаимодействие с панелью ImGui ---
    // Флаги WantCapture* вычислены в ImGui::NewFrame() (вызван в OnUpdate до
    // этого метода): если курсор над окном UI или идёт взаимодействие с
    // виджетом, игра свои мышь/клавиатуру игнорирует (см. imgui.cpp:
    // «do not dispatch mouse input data to your main application»).
    ImGuiIO& io = ImGui::GetIO();
    const bool uiWantsMouse = io.WantCaptureMouse;
    const bool uiWantsKeyboard = io.WantCaptureKeyboard;

    // ` — показать/скрыть панель. Обрабатывается до прочих клавиш: клавиша
    // не вводится в текстовые поля ImGui, конфликта нет.
    if (input_.IsKeyJustPressed(VK_OEM_3)) {
        debugUiVisible_ = !debugUiVisible_;
    }
    if (Driving() && input_.IsKeyJustPressed(VK_TAB) && GetForegroundWindow() == MainWindow().Handle()) {
        showRenderSettings_ = !showRenderSettings_;
        debugUiVisible_ = true;
    }

    // Затянутый слайдер/поле ввода «держит» клавиатуру: игровые клавиши
    // (F6/F7 — солнце, WASD — камера) в этот момент не обрабатываем.
    if (uiWantsKeyboard || GetForegroundWindow() != MainWindow().Handle()) {
        return;
    }

    // --- Переключатели режимов (фронт: срабатывает один раз на нажатие) ---
    if (Driving() && input_.IsKeyJustPressed('V')) {
        inspectCar_ = !inspectCar_;
        cameraMode_ = CameraMode::kChase;
        if (!inspectCar_) lookAround_ = 0;
        snapCamera_ = true;
    }
    if (input_.IsKeyJustPressed(VK_F1)) {
        if (cameraMode_ == CameraMode::kFree) cameraMode_ = CameraMode::kOrbit;
        else if (cameraMode_ == CameraMode::kOrbit && simulation_) cameraMode_ = CameraMode::kChase;
        else cameraMode_ = CameraMode::kFree;
    }
    if (simulation_ && input_.IsKeyJustPressed('C')) {
        inspectCar_ = false;
        cameraMode_ = cameraMode_ == CameraMode::kChase ? CameraMode::kHood : CameraMode::kChase;
        lookAround_ = 0;
        snapCamera_ = true;
    }
    if (input_.IsKeyJustPressed('M')) {
        settings_.muted = !settings_.muted;
        SaveUserSettings();
    }
    if (input_.IsKeyJustPressed(VK_F2)) {
        debugNormals_ = !debugNormals_;
    }
    if (input_.IsKeyJustPressed(VK_F3)) {
        wireframe_ = !wireframe_;
    }
    if (input_.IsKeyJustPressed(VK_F4)) {
        usePbr_ = !usePbr_;
        dsim::LogWrite(dsim::LogLevel::Info,
                       usePbr_ ? "Lighting: PBR" : "Lighting: Blinn-Phong");
    }
    if (input_.IsKeyJustPressed(VK_F5)) {
        debugShadow_ = !debugShadow_;
    }
    if (input_.IsKeyJustPressed(VK_F8)) {
        cloudsEnabled_ = !cloudsEnabled_;
    }
    if (input_.IsKeyJustPressed(VK_F9)) {
        useAces_ = !useAces_;
    }
    if (input_.IsKeyJustPressed(VK_F10)) {
        bloomEnabled_ = !bloomEnabled_;
    }
    if (input_.IsKeyJustPressed(VK_F11)) {
        taaEnabled_ = !taaEnabled_;
        fxaaEnabled_ = !taaEnabled_;
    }
    if (input_.IsKeyJustPressed(VK_F12)) {
        debugGeometry_ = !debugGeometry_;
    }
    if (input_.IsKeyJustPressed('O')) {
        ssaoEnabled_ = !ssaoEnabled_;
    }
    // В городе перемотка идёт по суточной траектории, в демо меняем высоту.
    if (cityLoaded_) {
        if (input_.IsKeyJustPressed('T')) clock_.running = !clock_.running;
        if (input_.IsKeyJustPressed('Y')) weather_.raining = !weather_.raining;
        if (input_.IsKeyJustPressed('P') && !weather_.raining && weather_.Rain() == 0)
            weather_.wetness = weather_.wetness > 0 ? 0.f : 1.f;
        const int seek = int(input_.IsKeyDown(VK_F7)) - int(input_.IsKeyDown(VK_F6));
        if (seek) clock_.SetTimeOfDay(clock_.TimeOfDay() + seek * deltaTime * 2.f);
    } else {
        if (input_.IsKeyDown(VK_F6)) clock_.sunElevation -= kSunSpeed * deltaTime;
        if (input_.IsKeyDown(VK_F7)) clock_.sunElevation += kSunSpeed * deltaTime;
        clock_.sunElevation = std::clamp(clock_.sunElevation, kMinSunElevation, kMaxSunElevation);
    }

    // --- Мышь ---
    // Дельты копятся в Window::WndProc (WM_MOUSEMOVE), забираем один раз
    // за кадр — тот же паттерн «отложенного события», что и у resize.
    // Дельты забираются ВСЕГДА, даже когда мышь принадлежит ImGui: иначе
    // накопленные за время наведения на панель движения «дёрнули» бы камеру
    // в кадре, когда курсор вернулся в сцену.
    float mouseDX = 0.0f;
    float mouseDY = 0.0f;
    MainWindow().ConsumeMouseDelta(mouseDX, mouseDY);
    const float wheelNotches = MainWindow().ConsumeWheelDelta();

    if (!uiWantsMouse && cameraMode_ == CameraMode::kChase && MainWindow().IsMouseLeftDown()) {
        lookAround_ = std::remainder(lookAround_ + mouseDX * kMouseSensitivity, DirectX::XM_2PI);
    }
    if (!uiWantsMouse && !Driving()) {
        if (MainWindow().IsMouseLeftDown()) {
            // Ось Y экрана направлена ВНИЗ, а pitch положителен при взгляде
            // вверх -> знак delta Y инвертируем.
            const float yawDelta = mouseDX * kMouseSensitivity;
            const float pitchDelta = -mouseDY * kMouseSensitivity;
            if (cameraMode_ == CameraMode::kFree) {
                freeCamera_.Look(yawDelta, pitchDelta);
            } else {
                orbitCamera_.Orbit(yawDelta, pitchDelta);
            }
        }

        // Колесо — зум только в орбитальном режиме (шаг мультипликативный,
        // см. OrbitCamera::Zoom: одинаковое ощущение и вблизи, и вдали).
        if (wheelNotches != 0.0f && cameraMode_ == CameraMode::kOrbit) {
            orbitCamera_.Zoom(wheelNotches > 0.0f ? 0.9f : 1.0f / 0.9f);
        }
    }

    if (cameraMode_ != CameraMode::kFree) {
        return;
    }

    // --- Свободная камера: WASD + Space/Ctrl, Shift — ускорение ---
    DirectX::XMFLOAT3 direction {};
    if (input_.IsKeyDown('W')) { direction.z += 1.0f; }
    if (input_.IsKeyDown('S')) { direction.z -= 1.0f; }
    if (input_.IsKeyDown('A')) { direction.x -= 1.0f; }
    if (input_.IsKeyDown('D')) { direction.x += 1.0f; }
    if (input_.IsKeyDown(VK_SPACE)) { direction.y += 1.0f; }
    if (input_.IsKeyDown(VK_CONTROL)) { direction.y -= 1.0f; }

    // Нормализация: иначе диагональное движение было в ~1.41 раза быстрее
    // прямых (вектор (1,0,1) длиннее (1,0,0)).
    const float length = std::sqrt(direction.x * direction.x +
                                   direction.y * direction.y +
                                   direction.z * direction.z);
    if (length > 0.0f) {
        direction.x /= length;
        direction.y /= length;
        direction.z /= length;
    }

    // Городской масштаб: скорость умножаем, чтобы квартал (~1.1 км)
    // можно было обойти за разумное время, а не минуты.
    const float cityScale = cityLoaded_ && !input_.IsKeyDown(VK_MENU) ? 8.0f : 1.0f;
    const float speed = (input_.IsKeyDown(VK_SHIFT) ? kSprintSpeed : kMoveSpeed) *
                        cityScale;
    freeCamera_.Move(direction, speed * deltaTime);
}

void Game::OnUpdate(float deltaTime)
{
    shadowDeltaTime_ = shadowSeries_ ? 1.f / 144.f : deltaTime;
    if (!profiling_ && !profileDrive_) measureFrame_ = debugUiVisible_ && (!Driving() || showRenderSettings_);
    if (measureFrame_ || profiling_ || profileDrive_) profiler_.BeginUpdate();
    // Состояния клавиш обновляем ДО чтения (см. Input.h — фронт-детекция).
    input_.Update();

    // Кадр ImGui: сначала бэкенды (время, шрифты), затем NewFrame — он
    // обновляет io.DisplaySize и вычисляет WantCaptureMouse/Keyboard,
    // которые читает HandleCameraInput ниже.
    ImGui_ImplWin32_NewFrame();
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();

    if (profiling_ || profileDrive_) {
        ProfileCity(deltaTime);
    } else {
        // Меню (M12) обрабатываем первым: пока оно открыто, физика, камеры и
        // управление машиной стоят на паузе (обслуживание — в HandleMenu).
        HandleMenu(deltaTime);
        if (!menuOpen_) {
            clock_.Advance((std::min)(deltaTime, 0.1f));
            HandleCameraInput(deltaTime);
        }
    }
    if (!menuOpen_) {
        if (!screenshotRequested_ || profileDrive_) {
            const float dt = (std::min)(deltaTime, 0.1f);
            weather_.Advance(dt, std::sin(clock_.sunElevation));
            signalTime_ = std::fmod(signalTime_ + dt, kSignalCycle);
            // За 32 с колебания ветвей и вертикальное падение капель повторяются.
            windPhase_ = std::fmod(windPhase_ + dt * DirectX::XM_2PI / 32, DirectX::XM_2PI);
            cloudTravel_ += dt * weather_.CloudSpeed();
            if (weather_.Rain() > 0) rainTime_ = std::fmod(rainTime_ + dt, 32.f);
        }
    }
    const bool wasLunar = environment_.lunar;
    environment_ = clock_.Evaluate(weather_);
    if (wasLunar != environment_.lunar) shadowHistory_.Invalidate();
    if (!menuOpen_ && simulation_ && !profiling_ && (!shadowSeries_ || shadowSeriesFrame_ == 0))
        UpdateCar(deltaTime);

    // Счётчик FPS: копим время и кадры, заголовок обновляем раз в 0.5 секунды.
    fpsTimer_ += deltaTime;
    ++frameCounter_;

    if (fpsTimer_ >= 0.5f) {
        const double fps = static_cast<double>(frameCounter_) / fpsTimer_;
        currentFps_ = static_cast<float>(fps); // для панели ImGui
        MainWindow().SetTitle(std::format(L"Driving Sim | {:.1f} FPS | {} | {} | {}{}",
                                          fps, Driving() ? L"Driving" :
                                              cameraMode_ == CameraMode::kFree ? L"Free cam" : L"Orbit cam",
                                          usePbr_ ? L"PBR" : L"Blinn-Phong",
                                          useAces_ ? L"ACES" : L"Reinhard",
                                          debugShadow_ ? L" | Shadow map" : L""));

        fpsTimer_ = 0.0f;
        frameCounter_ = 0;
    }
}

void Game::OnRender()
{
    if (measureFrame_) profiler_.BeginRender();
    sceneStats_ = {};
    shadowStats_ = {};
    // --- Камера -> viewProj ---
    const float aspect = static_cast<float>(device_.Width()) /
                         static_cast<float>(device_.Height());

    dsim::Camera* camera = &orbitCamera_;
    if (cameraMode_ != CameraMode::kOrbit) {
        camera = &freeCamera_;
    }

    freeCamera_.SetFieldOfView(inspectCar_ && cameraMode_ == CameraMode::kChase
        ? DirectX::XMConvertToRadians(29.f) : DirectX::XMConvertToRadians(60.f));
    const DirectX::XMMATRIX view = camera->GetViewMatrix(); // виртуальный вызов
    if (cityLoaded_) {
        // Выше крыш приближаем диапазон глубины к сцене: при виде с высоты
        // километра near=1 м даёт шаг D24 около 6 см, near=20 м — около 3 мм.
        const float nearZ = (std::max)(1.0f, (camera->GetPosition().y - 60.0f) * 0.025f);
        camera->SetClipRange(cameraMode_ == CameraMode::kHood ? 0.15f : nearZ, 3600.0f);
    }
    const DirectX::XMMATRIX projection = camera->GetProjectionMatrix(aspect);
    const DirectX::XMMATRIX stableViewProjection = view * projection;
    const bool temporalActive = taaEnabled_ && !debugShadow_ && !debugNormals_ && !debugGeometry_;
    if (temporalActive) {
        const auto position = camera->GetPosition();
        const DirectX::XMFLOAT2 scale {DirectX::XMVectorGetX(projection.r[0]), DirectX::XMVectorGetY(projection.r[1])};
        const float dx = position.x - temporalCameraPosition_.x;
        const float dy = position.y - temporalCameraPosition_.y;
        const float dz = position.z - temporalCameraPosition_.z;
        // Резкий перенос, смена камеры или поля зрения не используют старую историю.
        constexpr float kCutDistance = 5.0f;
        if (temporalCameraMode_ != static_cast<int>(cameraMode_) ||
            dx*dx + dy*dy + dz*dz > kCutDistance*kCutDistance ||
            std::abs(scale.x - temporalProjectionScale_.x) > 0.0001f ||
            std::abs(scale.y - temporalProjectionScale_.y) > 0.0001f) {
            temporalHistory_.Invalidate();
            temporalFrame_ = 0;
            motionHistoryValid_ = false;
        }
        temporalCameraPosition_ = position;
        temporalProjectionScale_ = scale;
        temporalCameraMode_ = static_cast<int>(cameraMode_);
    }
    if (!temporalActive) {
        temporalHistory_.Invalidate();
        temporalFrame_ = 0;
    }
    const auto jitter = temporalActive ? dsim::TemporalJitter(temporalFrame_++) : DirectX::XMFLOAT2 {};
    const auto sceneProjection = temporalActive
        ? dsim::ApplyTemporalJitter(projection, jitter, device_.Width(), device_.Height()) : projection;

    FrameConstants frameConstants {};
    // Строковая конвенция DirectXMath: v * V * P -> объединённая матрица
    // равна V * P (порядок умножения «слева направо», см. mesh.vert.hlsl).
    frameConstants.viewProj = DirectX::XMMatrixMultiply(view, sceneProjection);
    frameConstants.invViewProj = DirectX::XMMatrixInverse(nullptr, frameConstants.viewProj);

    frameConstants.cameraPosition = camera->GetPosition();
    SelectDetailLevels(frameConstants.cameraPosition);
    frameConstants.debugMode = debugNormals_ ? 1.0f : 0.0f;
    frameConstants.usePbr = usePbr_ ? 1.0f : 0.0f;
    const auto& light = environment_.MainLight();
    frameConstants.toSun = environment_.sun.direction;
    frameConstants.toLight = light.direction;
    frameConstants.lightColor = light.color;
    frameConstants.lightIntensity = light.intensity;
    frameConstants.daylight = environment_.daylight;
    frameConstants.skyAmbient = environment_.skyAmbient;
    frameConstants.ambientScale = environment_.ambientScale;
    frameConstants.fogColor = environment_.fogColor;
    frameConstants.fogDensity = volumeEnabled_ ? environment_.fogDensity * fogMultiplier_ : 0.f;
    controls_.autoExposure = autoExposure_ ? 1.f : 0.f;
    controls_.exposureDt = std::clamp(shadowDeltaTime_, 0.f, 0.1f);
    controls_.pixelCount = device_.Width() * device_.Height();
    frameConstants.controls = controls_;
    frameConstants.controls.padding[0] = temporalActive ? static_cast<float>(temporalFrame_ % 8) : 0.f;
    frameConstants.lampPower = environment_.lampPower;
    frameConstants.shadowStrength = environment_.shadowStrength;
    frameConstants.lunar = environment_.lunar ? 1.f : 0.f;
    frameConstants.wetRoad = weather_.wetness;
    frameConstants.rain = weather_.Rain();
    frameConstants.rainTime = rainTime_;
    frameConstants.wind = {windPhase_, 1.f + 0.6f * weather_.storm,
                           static_cast<float>(cloudTravel_), weather_.storm};
    frameConstants.currViewProjNoJitter = stableViewProjection;
    frameConstants.prevViewProjNoJitter = motionHistoryValid_ ? prevViewProjNoJitter_ : stableViewProjection;
    frameConstants.prevWind = motionHistoryValid_ ? prevWind_ : frameConstants.wind;
    frameConstants.cloudsEnabled = cloudsEnabled_ ? 1.0f : 0.0f;
    frameConstants.useAces = useAces_ ? 1.0f : 0.0f;
    frameConstants.bloomEnabled = bloomEnabled_ ? 1.0f : 0.0f;
    frameConstants.aaMode = temporalActive ? (temporalMaskDebug_ ? 0.f : 2.f) : (fxaaEnabled_ ? 1.f : 0.f);
    frameConstants.ssaoEnabled = ssaoEnabled_ && !debugNormals_ ? 1.0f : 0.0f;
    UpdateStreetLights(frameConstants);
    const bool lightShadows = shadowsEnabled_ && light.intensity > 0;
    if (!stableShadows_ || debugShadow_ || debugGeometry_ || debugNormals_)
        shadowHistory_.Invalidate();
    if (measureFrame_) profiler_.Mark(Pass::kStart);
    frameConstants.shadowTexel = lightShadows ? 1.0f / dsim::kShadowSize : 0.0f;
    if (lightShadows || debugShadow_) {
        frameConstants.pcfRadius = shadowPcf_ ? environment_.pcfRadius : 0.0f; // тексели ближнего слоя
        frameConstants.contactLength = contactShadows_ ? 0.08f : 0.0f; // метры
        frameConstants.contactThickness = 0.025f; // допустимая разница глубин, м
        // 54 м — высота самой высокой башни, ещё 6 м оставляем под детали.
        // На закате ограничиваем запас диагональю квартала (1500 м).
        const float casterMargin = cityLoaded_
            ? 60.0f / (std::max)(light.direction.y, 0.04f) : 24.0f;
        frameConstants.lightViewProj = dsim::BuildShadowMatrices(
            view, projection, light.direction, casterMargin,
            cityLoaded_ ? dsim::kCityShadowRange : dsim::kDemoShadowRange, frameConstants.cascades);
        RenderShadowMap(frameConstants);
    }
    if (spotPass_.count) {
        RenderShadowMap(frameConstants, true);
        if (measureFrame_) profiler_.Mark(Pass::kSpot);
    }
    if (!debugShadow_) {
        frameConstants_.Update(&frameConstants, sizeof(frameConstants));
        atmosphere_.Update(device_, frameConstants, frameConstants_.Get(), shadowDeltaTime_,
                           shadowDebugVertexShader_.Get(), skyPixelShader_.Get(), rasterizerSolid_.Get());
    }
    if (simulation_ && !debugShadow_ && !debugNormals_ && usePbr_) {
        RenderCarReflections(frameConstants);
        if (measureFrame_) profiler_.Mark(Pass::kReflections);
    }
    // Возвращаем камеру после проходов теней и отражений.
    frameConstants_.Update(&frameConstants, sizeof(frameConstants));

    // F5 рисуется напрямую в backbuffer; основная сцена — сначала в HDR.
    const float clearColor[4] = { 0.06f, 0.08f, 0.11f, 1.0f };
    device_.BeginFrame(clearColor, !debugShadow_);

    // BeginFrame уже отвязал DSV карты: можно читать её в обоих режимах.
    ID3D11ShaderResourceView* shadow = shadowResourceView_.Get();
    device_.Context()->PSSetShaderResources(1, 1, &shadow);
    if (debugShadow_) {
        motionHistoryValid_ = false;
        DrawShadowDebug();
    } else {
        DrawSky();
        if (measureFrame_) profiler_.Mark(Pass::kSky);
        device_.BeginGeometry();
        DrawScene(frameConstants);
        // Запоминаем позу всех деталей кузова и колёс, включая отсечённые камерой.
        for (auto* part : carParts_) part->instance.prevWorld = part->instance.world;
        prevViewProjNoJitter_ = stableViewProjection;
        prevWind_ = frameConstants.wind;
        motionHistoryValid_ = true;
        if (measureFrame_) profiler_.Mark(Pass::kGeometry);
        if (debugGeometry_) {
            DrawGeometryDebug();
        } else {
            if (ssaoEnabled_ && !debugNormals_) {
                DrawSsao();
                if (measureFrame_) profiler_.Mark(Pass::kSsao);
            }
            DrawLighting(frameConstants, lightShadows && !debugNormals_);
            if (measureFrame_) profiler_.Mark(Pass::kLighting);
            if (volumeEnabled_ && !debugNormals_) {
                DrawVolume();
                if (measureFrame_) profiler_.Mark(Pass::kVolume);
            }
            if (!debugNormals_) {
                UpdateExposure();
                if (measureFrame_) profiler_.Mark(Pass::kExposure);
            }
            if (bloomEnabled_ && !debugNormals_) {
                DrawBloom();
                if (measureFrame_) profiler_.Mark(Pass::kBloom);
            }
            ID3D11ShaderResourceView* scene = device_.HdrSceneView();
            if (temporalActive) {
                scene = temporalHistory_.Resolve(device_, shadowDebugVertexShader_.Get(),
                    rasterizerSolid_.Get(), debugDepthState_.Get(), stableViewProjection, jitter,
                    temporalMaskDebug_);
            }
            DrawPostProcess(scene);
            if (frameConstants.rain > 0 && !debugNormals_) DrawRain();
            if (measureFrame_) profiler_.Mark(Pass::kPost);
        }
    }

    // Снимок до Present. Только --screenshot-ui включает интерфейс в кадр.
    if (captureUi_) DrawDebugUI();
    // Для TAA дождёмся заполнения истории.
    if (shadowSeries_) {
        // Детерминированная серия: неподвижная камера и шаг солнца 0,0025 часа
        // (примерно 75 мс при стандартной длительности суток).
        const auto path = ExeDirectory() + std::format(L"shadow-frame-{:02}.raw", shadowSeriesFrame_);
        if (!device_.CaptureFrameRaw(path)) {
            dsim::LogWrite(dsim::LogLevel::Error, "Shadow series capture failed");
            PostMessageW(MainWindow().Handle(), WM_CLOSE, 0, 0);
        } else if (++shadowSeriesFrame_ == 13) {
            PostMessageW(MainWindow().Handle(), WM_CLOSE, 0, 0);
        } else {
            clock_.SetTimeOfDay(clock_.TimeOfDay() + 0.0025f);
            if (shadowSeriesMove_) {
                auto eye = freeCamera_.GetPosition();
                // Небольшой боковой сдвиг для проверки репроекции истории.
                eye.x += 0.1f;
                freeCamera_.SetPosition(eye);
            }
        }
    } else if (screenshotRequested_ && (!profileDrive_ || phaseTime_ >= 7.f) &&
        (!temporalActive || temporalFrame_ >= 16)) {
        screenshotRequested_ = false;
        wchar_t capturePath[32768] {};
        const DWORD captureLength = GetEnvironmentVariableW(L"DSIM_SCREENSHOT_PATH", capturePath,
                                                             static_cast<DWORD>(std::size(capturePath)));
        const std::wstring path = captureLength > 0 && captureLength < std::size(capturePath)
            ? std::wstring(capturePath, captureLength) : ExeDirectory() + L"frame.raw";
        const bool ok = device_.CaptureFrameRaw(path);
        dsim::LogWrite(dsim::LogLevel::Info, std::format(
            "Scene: {} draws, {} vertices, occluded {} groups / {} instances",
            sceneStats_.draws, sceneStats_.vertices, sceneStats_.occludedGroups, sceneStats_.occludedInstances));
        dsim::LogWrite(dsim::LogLevel::Info, std::format(
            "Screenshot {} -> {}", ok ? "saved" : "FAILED", dsim::ToUtf8(path)));
        if (screenshotExit_) PostMessageW(MainWindow().Handle(), WM_CLOSE, 0, 0);
    }

    // Отладочная панель — поверх готового кадра (после постобработки).
    if (!captureUi_) DrawDebugUI();
    if (!screenshotRequested_) captureUi_ = false;

    if (measureFrame_) profiler_.BeforePresent();
    device_.EndFrame();
    if (measureFrame_) profiler_.AfterPresent();
}

void Game::DrawLighting(const FrameConstants& frame, bool lightShadows)
{
    ID3D11DeviceContext* context = device_.Context();
    if (stableShadows_) {
        DirectX::XMFLOAT4 carSphere {};
        for (const auto* part : carParts_) {
            if (part->carNode != 0) continue;
            // Убираем локальное смещение детали из той же позы, что рисует карта.
            const auto body = DirectX::XMMatrixInverse(nullptr, part->world) * part->instance.world;
            constexpr float kCarRadius = 3.5f; // кузов с запасом на край PCF, м
            DirectX::XMStoreFloat4(&carSphere, DirectX::XMVectorSetW(body.r[3], kCarRadius));
            break;
        }
        shadowHistory_.Begin(device_, frame.viewProj, frame.cameraPosition, frame.toLight,
                             static_cast<int>(cameraMode_), lightShadows, shadowDeltaTime_, carSphere);
    } else {
        device_.BeginLighting();
        ID3D11Buffer* empty = nullptr;
        context->PSSetConstantBuffers(2, 1, &empty);
    }
    ID3D11ShaderResourceView* geometry[] = { device_.GeometryNormalView(), device_.GeometryDepthView() };
    ID3D11ShaderResourceView* materials[] = { device_.MaterialDataView(0), device_.MaterialDataView(1) };
    context->PSSetShaderResources(4, 2, geometry);
    context->PSSetShaderResources(8, 2, materials);
    auto* environment = environmentView_.Get();
    context->PSSetShaderResources(11, 1, &environment);
    auto* facades = facadeView_.Get();
    context->PSSetShaderResources(32, 1, &facades);
    auto* spots = spotPass_.count ? spotPass_.resource.Get() : nullptr;
    context->PSSetShaderResources(dsim::SpotShadowPass::kSlot, 1, &spots);
    auto* linear = checkerTexture_.Sampler();
    context->PSSetSamplers(4, 1, &linear);
    ID3D11Buffer* frameBuffer = frameConstants_.Get();
    context->PSSetConstantBuffers(0, 1, &frameBuffer);
    ID3D11Buffer* lights = streetLightBuffer_.Get();
    context->PSSetConstantBuffers(1, 1, &lights);
    ID3D11SamplerState* shadowSampler = shadowSampler_.Get();
    context->PSSetSamplers(1, 1, &shadowSampler);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadowDebugVertexShader_.Get(), nullptr, 0);
    context->PSSetShader(lightingPixelShader_.Get(), nullptr, 0);
    context->RSSetState(rasterizerSolid_.Get());
    context->OMSetDepthStencilState(debugDepthState_.Get(), 0);
    context->Draw(3, 0);
    if (stableShadows_) {
        shadowHistory_.End();
        ID3D11ShaderResourceView* empty[] = {nullptr, nullptr};
        context->PSSetShaderResources(6, 2, empty);
        context->PSSetShaderResources(12, 1, empty);
        ID3D11Buffer* noConstants = nullptr;
        context->PSSetConstantBuffers(2, 1, &noConstants);
    }
}

void Game::DrawSsao()
{
    // RTV/DSV сцены отвязываются до чтения нормалей и глубины.
    device_.BeginSsaoPass();
    ID3D11DeviceContext* context = device_.Context();
    ID3D11ShaderResourceView* views[] = { device_.GeometryNormalView(), device_.GeometryDepthView() };
    context->PSSetShaderResources(4, 2, views);
    ID3D11Buffer* frame = frameConstants_.Get();
    context->PSSetConstantBuffers(0, 1, &frame);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadowDebugVertexShader_.Get(), nullptr, 0);
    context->PSSetShader(ssaoPixelShader_.Get(), nullptr, 0);
    context->RSSetState(rasterizerSolid_.Get());
    context->OMSetDepthStencilState(debugDepthState_.Get(), 0);
    context->Draw(3, 0);
}

void Game::DrawGeometryDebug()
{
    // Отвязываем DSV/RTV сцены, прежде чем читать те же текстуры как SRV.
    device_.BeginPostProcess();
    ID3D11DeviceContext* context = device_.Context();
    ID3D11ShaderResourceView* views[] = { device_.GeometryNormalView(), device_.GeometryDepthView() };
    context->PSSetShaderResources(4, 2, views);
    ID3D11ShaderResourceView* materialViews[] = { device_.MaterialDataView(0), device_.MaterialDataView(1) };
    context->PSSetShaderResources(8, 2, materialViews);
    ID3D11Buffer* frame = frameConstants_.Get();
    context->PSSetConstantBuffers(0, 1, &frame);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadowDebugVertexShader_.Get(), nullptr, 0);
    context->PSSetShader(geometryDebugPixelShader_.Get(), nullptr, 0);
    context->RSSetState(rasterizerSolid_.Get());
    context->OMSetDepthStencilState(debugDepthState_.Get(), 0);
    context->Draw(3, 0);
}

void Game::DrawVolume()
{
    // Сразу после DrawLighting: DSV снят, глубина t5, CSM t1/s1, b0
    // и полноэкранный треугольник уже привязаны. До Bloom его первая
    // текстура RGBA16F свободна даже при выключенном размытии.
    auto* context = device_.Context();
    device_.BeginBloomPass(0);
    context->PSSetShader(volumeShader_.Get(), nullptr, 0);
    context->Draw(3, 0);

    device_.BeginLighting();
    auto* volume = device_.BloomView(0);
    context->PSSetShaderResources(3, 1, &volume);
    context->PSSetShader(volumeResolveShader_.Get(), nullptr, 0);
    context->OMSetBlendState(volumeBlend_.Get(), nullptr, UINT_MAX);
    context->Draw(3, 0);
    context->OMSetBlendState(nullptr, nullptr, UINT_MAX);
    ID3D11ShaderResourceView* empty = nullptr;
    context->PSSetShaderResources(3, 1, &empty);
}

void Game::UpdateExposure()
{
    auto* context = device_.Context();
    context->OMSetRenderTargets(0, nullptr, nullptr);
    ID3D11UnorderedAccessView* outputs[] = {histogramUav_.Get(), exposureUav_.Get()};
    context->CSSetUnorderedAccessViews(0, 2, outputs, nullptr);
    if (autoExposure_) {
        constexpr UINT kZero[4] {};
        context->ClearUnorderedAccessViewUint(histogramUav_.Get(), kZero);
        auto* scene = device_.HdrSceneView();
        context->CSSetShaderResources(0, 1, &scene);
        context->CSSetShader(histogramShader_.Get(), nullptr, 0);
        constexpr UINT kTile = 16;
        context->Dispatch((device_.Width()+kTile-1)/kTile, (device_.Height()+kTile-1)/kTile, 1);
        ID3D11ShaderResourceView* empty = nullptr;
        context->CSSetShaderResources(0, 1, &empty);
    }
    auto* frame = frameConstants_.Get();
    context->CSSetConstantBuffers(0, 1, &frame);
    context->CSSetShader(exposureShader_.Get(), nullptr, 0);
    context->Dispatch(1, 1, 1);
    controls_.resetExposure = 0;
    ID3D11UnorderedAccessView* emptyOutputs[2] {};
    context->CSSetUnorderedAccessViews(0, 2, emptyOutputs, nullptr);
    context->CSSetShader(nullptr, nullptr, 0);
    auto* view = exposureView_.Get();
    context->PSSetShaderResources(30, 1, &view);
}

void Game::DrawBloom()
{
    ID3D11DeviceContext* context = device_.Context();
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadowDebugVertexShader_.Get(), nullptr, 0);
    context->RSSetState(rasterizerSolid_.Get());
    context->OMSetDepthStencilState(debugDepthState_.Get(), 0);
    ID3D11SamplerState* sampler = device_.PostSampler();
    context->PSSetSamplers(2, 1, &sampler);

    // Проход 1: HDR -> уменьшенная текстура ярких участков.
    device_.BeginBloomPass(0);
    ID3D11ShaderResourceView* hdr = device_.HdrSceneView();
    context->PSSetShaderResources(2, 1, &hdr);
    context->PSSetShader(bloomExtractShader_.Get(), nullptr, 0);
    context->Draw(3, 0);

    // Проход 2: яркие участки -> вторая, размытая текстура.
    device_.BeginBloomPass(1);
    ID3D11ShaderResourceView* bright = device_.BloomView(0);
    context->PSSetShaderResources(3, 1, &bright);
    context->PSSetShader(bloomBlurShader_.Get(), nullptr, 0);
    context->Draw(3, 0);
}

void Game::DrawPostProcess(ID3D11ShaderResourceView* scene)
{
    device_.BeginPostProcess();
    ID3D11DeviceContext* context = device_.Context();
    context->PSSetShaderResources(2, 1, &scene);
    ID3D11ShaderResourceView* bloom = bloomEnabled_ && !debugNormals_
        ? device_.BloomView(1) : nullptr;
    context->PSSetShaderResources(3, 1, &bloom);
    ID3D11ShaderResourceView* ssao = ssaoEnabled_ && !debugNormals_ ? device_.SsaoView() : nullptr;
    context->PSSetShaderResources(6, 1, &ssao);
    ID3D11ShaderResourceView* ambient = ssaoEnabled_ && !debugNormals_ ? device_.AmbientView() : nullptr;
    context->PSSetShaderResources(7, 1, &ambient);
    if (weather_.wetness > 0 || weather_.Rain() > 0) {
        ID3D11ShaderResourceView* geometry[] = {device_.GeometryNormalView(), device_.GeometryDepthView()};
        context->PSSetShaderResources(4, 2, geometry);
    }
    ID3D11SamplerState* sampler = device_.PostSampler();
    context->PSSetSamplers(2, 1, &sampler);
    ID3D11Buffer* frame = frameConstants_.Get();
    context->PSSetConstantBuffers(0, 1, &frame);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadowDebugVertexShader_.Get(), nullptr, 0);
    context->PSSetShader(postPixelShader_.Get(), nullptr, 0);
    context->RSSetState(rasterizerSolid_.Get());
    context->OMSetDepthStencilState(debugDepthState_.Get(), 0);
    context->Draw(3, 0);
    ID3D11ShaderResourceView* empty = nullptr;
    context->PSSetShaderResources(30, 1, &empty);
}

void Game::DrawRain()
{
    // Поверх готового кадра, до HUD. Буфер глубины уже привязан к t5.
    auto* context = device_.Context();
    ID3D11Buffer* frame = frameConstants_.Get();
    context->VSSetConstantBuffers(0, 1, &frame);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context->VSSetShader(rainVertexShader_.Get(), nullptr, 0);
    context->PSSetShader(rainPixelShader_.Get(), nullptr, 0);
    context->OMSetBlendState(rainBlend_.Get(), nullptr, UINT_MAX);
    context->DrawInstanced(4, 16384, 0, 0); // в среднем капля на кубометр
    context->OMSetBlendState(nullptr, nullptr, UINT_MAX);
}

void Game::DrawDebugUI()
{
    // Виджеты строим ТОЛЬКО если панель видимая; ImGui::Render() вызывается
    // каждый кадр (иначе NewFrame/Render рассинхронизируются).
    if (debugUiVisible_ && Driving()) DrawDrivingHud();
    if (debugUiVisible_ && (!Driving() || showRenderSettings_)) {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSizeConstraints(ImVec2(300, 120),
            ImVec2(600, (std::max)(120.0f, ImGui::GetIO().DisplaySize.y - 24)));
        ImGui::SetNextWindowSize(ImVec2(350, 0), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Render Debug")) {
            if (simulation_) {
                // Подсказка о клавишах по умолчанию (M12); переназначение —
                // в меню: ESC → Настройки.
                ImGui::Text("Arrows drive (gas / brake-reverse), steer");
                ImGui::Text("Space handbrake   R reset   ESC menu");
                if (engineSound_.Available() &&
                    ImGui::Checkbox("Mute (M)", &settings_.muted)) SaveUserSettings();
                ImGui::SeparatorText("Time of day");
                ImGui::Checkbox("Run clock (T)", &clock_.running);
                float hour = clock_.TimeOfDay();
                if (ImGui::SliderFloat("Hour", &hour, 0, 24, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                    clock_.SetTimeOfDay(hour);
                float minutes = 1440.f / clock_.timeScale;
                if (ImGui::SliderFloat("Day (min)", &minutes, 1, 60, "%.1f", ImGuiSliderFlags_AlwaysClamp))
                    clock_.timeScale = 1440.f / minutes;
                if (ImGui::Button("Dawn")) clock_.SetTimeOfDay(6.25f);
                ImGui::SameLine();
                if (ImGui::Button("Noon")) clock_.SetTimeOfDay(12);
                ImGui::SameLine();
                if (ImGui::Button("Sunset")) clock_.SetTimeOfDay(17.6f);
                ImGui::SameLine();
                if (ImGui::Button("Night")) clock_.SetTimeOfDay(22);
                ImGui::Checkbox("Rain (Y)", &weather_.raining);
                ImGui::Text("Rain %.0f%%   Cloud speed %.1f m/s", weather_.Rain() * 100,
                            weather_.CloudSpeed());
                ImGui::BeginDisabled(weather_.raining || weather_.Rain() > 0);
                ImGui::SliderFloat("Wetness (P)", &weather_.wetness, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::EndDisabled();
                ImGui::SeparatorText("Renderer");
            }
            constexpr auto kClamp = ImGuiSliderFlags_AlwaysClamp;
            if (ImGui::CollapsingHeader("Atmosphere")) {
                ImGui::Checkbox("Volumetric light and fog", &volumeEnabled_);
                ImGui::BeginDisabled(!volumeEnabled_);
                ImGui::SliderFloat("Fog Density", &fogMultiplier_, 0, 5, "%.2fx", kClamp);
                ImGui::SliderFloat("Fog Height Falloff", &controls_.fogHalfHeight, 5, 200, "%.0f m", kClamp);
                ImGui::SliderFloat("Mie G", &controls_.mieG, 0, 0.95f, "%.2f", kClamp);
                ImGui::SliderFloat("Sun shafts", &controls_.shaftStrength, 0, 4, "%.2fx", kClamp);
                ImGui::EndDisabled();
            }
            if (ImGui::CollapsingHeader("Exposure and bloom")) {
                ImGui::Checkbox("Auto exposure", &autoExposure_);
                if (autoExposure_) {
                    ImGui::SliderFloat("Min EV", &controls_.minEV, -5, controls_.maxEV, "%.2f", kClamp);
                    ImGui::SliderFloat("Max EV", &controls_.maxEV, controls_.minEV, 5, "%.2f", kClamp);
                    ImGui::SliderFloat("To light", &controls_.lightRate, 0.1f, 10, "%.1f /s", kClamp);
                    ImGui::SliderFloat("To dark", &controls_.darkRate, 0.1f, 10, "%.1f /s", kClamp);
                } else {
                    ImGui::SliderFloat("Manual EV", &controls_.manualEV, -5, 5, "%.2f", kClamp);
                }
                ImGui::SliderFloat("Bloom threshold", &controls_.bloomThreshold, 0.1f, 5, "%.2f", kClamp);
                ImGui::SliderFloat("Bloom strength", &controls_.bloomStrength, 0, 1, "%.2f", kClamp);
            }
            ImGui::Text("FPS: %.1f", currentFps_);
            ImGui::SameLine();
            bool vsync = device_.VSyncEnabled();
            if (ImGui::Checkbox("VSync", &vsync)) device_.SetVSync(vsync);
            ImGui::Text("Scene: %u draws / %u vertices", sceneStats_.draws, sceneStats_.vertices);
            ImGui::Text("Shadows: %u draws / %u vertices", shadowStats_.draws, shadowStats_.vertices);
            ImGui::Text("Visible: %u / %zu", sceneStats_.instances, renderObjects_.size());
            ImGui::Text("Outside: %u   Far: %u", sceneStats_.outside, sceneStats_.distant);
            ImGui::Checkbox("Frustum + distance culling", &culling_);
            ImGui::Checkbox("Occlusion culling", &occlusion_);
            ImGui::Text("Occluded: %u groups / %u instances",
                        sceneStats_.occludedGroups, sceneStats_.occludedInstances);
            ImGui::SeparatorText("Camera (F1)");
            if (ImGui::RadioButton("Orbit", cameraMode_ == CameraMode::kOrbit)) {
                cameraMode_ = CameraMode::kOrbit;
            }
            ImGui::SameLine();
            if (ImGui::RadioButton("Free", cameraMode_ == CameraMode::kFree)) {
                cameraMode_ = CameraMode::kFree;
            }
            if (simulation_) {
                ImGui::SameLine();
                if (ImGui::Button("Drive (C)")) cameraMode_ = CameraMode::kChase;
            }
            if (cityLoaded_) {
                if (ImGui::Button("Boulevard")) {
                    freeCamera_ = streetStart_;
                    cameraMode_ = CameraMode::kFree;
                }
                ImGui::SameLine();
                if (ImGui::Button("Stage")) SetCityView({82, 4, 49}, 1.76f, -0.07f);
                ImGui::SameLine();
                if (ImGui::Button("Voskhod")) SetCityView({457, 5, -419}, -1.44f, 0);
                ImGui::SameLine();
                if (ImGui::Button("Fasol")) SetCityView({-178, 2.2f, -194}, -1.18f, 0.02f);
                // Высота панорамной камеры, направление вдоль центрального участка.
                if (ImGui::Button("Sber")) SetCityView({-128, 2.7f, 22.7f}, 1.712f, -0.085f);
                ImGui::SameLine();
                if (ImGui::Button("Midpoint")) SetCityView({22, 2.7f, 1.4f}, 1.712f, -0.085f);
                ImGui::SameLine();
                if (ImGui::Button("Magnit")) SetCityView({161, 2.7f, -18.4f}, 1.712f, -0.085f);
                ImGui::SameLine();
                if (ImGui::Button("Bend")) SetCityView({-137, 19, 3}, -0.68f, -0.82f);
                if (ImGui::Button("Parking")) SetCityView({-130, 9.5f, 18}, 0.91f, -0.54f);
                ImGui::SameLine();
                if (ImGui::Button("Shops")) SetCityView({-77, 3.1f, 13}, 1.16f, -0.02f);
                ImGui::SameLine();
                if (ImGui::Button("Facade")) SetCityView({-16, 5, 20}, 0.82f, 0.17f);
                ImGui::SameLine();
                if (ImGui::Button("Crossing")) SetCityView({75, 2.7f, -6.2f}, 1.712f, -0.085f);
                if (ImGui::Button("Trees")) SetCityView({63, 1.8f, -9}, 2.02f, 0.32f);
                ImGui::SameLine();
                if (ImGui::Button("Alley")) SetCityView({64, 1.35f, -21}, 1.37f, -0.07f);
                if (ImGui::Button("District")) SetCityView({-8, 1180, -180}, 0.146f, -1.40f);
                ImGui::SameLine();
                if (ImGui::Button("Ring")) SetCityView({-547, 95, -484}, 0.22f, -0.80f);
                ImGui::SameLine();
                if (ImGui::Button("Courtyard")) SetCityView({225, 7, 126}, 1.71f, -0.23f);
                ImGui::SameLine();
                if (ImGui::Button("Arch")) SetCityView({-15.1f, 2, 15}, 0.143f, 0.06f);
                if (ImGui::Button("School 35")) SetCityView({87.1f, 2.55f, -6.9f}, -3.039f, -0.035f);
                ImGui::SameLine();
                if (ImGui::Button("Gate")) SetCityView({85.9f, 1.75f, -25}, -3.003f, 0.06f);
                ImGui::SameLine();
                if (ImGui::Button("Mall")) SetCityView({203, 2.35f, -41}, -2.05f, 0.075f);
                ImGui::SameLine();
                if (ImGui::Button("Campus")) SetCityView({158, 95, 29}, -2.84f, -0.74f);
                ImGui::TextDisabled("Hold Alt for slow flight");
            }

            ImGui::SeparatorText("Lighting");
            ImGui::Checkbox("Object shadows", &shadowsEnabled_);
            ImGui::Checkbox("Spot light shadows", &spotShadows_);
            ImGui::Text("Spot shadows: %u maps, GPU %.3f ms", spotPass_.count, profiler_.SpotMs());
            ImGui::Checkbox("Stabilize shadows", &stableShadows_);
            ImGui::Checkbox("Full geometry in distant shadows", &fullShadowGeometry_);
            ImGui::BeginDisabled(!treeColor_.Get());
            ImGui::Checkbox("Tree impostors", &treeImpostors_);
            ImGui::EndDisabled();
            ImGui::Text("Active impostors: %u", sceneStats_.impostors);
            if (!cityLoaded_) ImGui::SliderFloat("Sun elevation", &clock_.sunElevation,
                                                 kMinSunElevation, kMaxSunElevation, "%.2f");
            ImGui::Checkbox("Clouds (F8)", &cloudsEnabled_);
            ImGui::Checkbox("ACES tonemapping (F9)", &useAces_);
            ImGui::Checkbox("PBR (F4)", &usePbr_);

            ImGui::SeparatorText("Post-processing");
            ImGui::Checkbox("Bloom (F10)", &bloomEnabled_);
            int aa = taaEnabled_ ? 2 : (fxaaEnabled_ ? 1 : 0);
            if (ImGui::Combo("AA (F11)", &aa, "Off\0FXAA\0TAA + CAS\0")) {
                taaEnabled_ = aa == 2;
                fxaaEnabled_ = aa == 1;
            }
            ImGui::Checkbox("SSAO (O)", &ssaoEnabled_);

            ImGui::SeparatorText("Debug views");
            ImGui::Checkbox("Normals (F2)", &debugNormals_);
            ImGui::Checkbox("Wireframe (F3)", &wireframe_);
            ImGui::Checkbox("Shadow map (F5)", &debugShadow_);
            ImGui::Checkbox("G-buffer (F12)", &debugGeometry_);

            // Атрибуция ODbL (см. docs/ARCHITECTURE.md, решение #13).
            if (cityLoaded_) {
                ImGui::SeparatorText("City block");
                ImGui::Text("Togliatti / Kulibina Boulevard");
                ImGui::TextWrapped("%s (ODbL)", cityCopyright_.c_str());
                ImGui::Text("openstreetmap.org/copyright");
            }
        }
        ImGui::End();
    }
    // Меню рисуется поверх прочих окон и независимо от debugUiVisible_.
    DrawMenu();
    ImGui::Render();

    // DX11-бэкенд рисует в УЖЕ привязанный render target и сам ставит
    // viewport/шейдеры/blend (см. ImGui_ImplDX11_SetupRenderState). Привязываем
    // RTV backbuffer'а явно: в режимах F5/F12 после постобработки состояние
    // OM может отличаться. Depth-тест у ImGui выключен, DSV не нужен.
    ID3D11DeviceContext* context = device_.Context();
    ID3D11RenderTargetView* backbuffer = device_.BackBufferView();
    context->OMSetRenderTargets(1, &backbuffer, /*DepthStencilView=*/nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

void Game::DrawSky()
{
    // Фон рисуется первым: depth test выключен, глубина остаётся очищенной.
    // Вершины полноэкранного треугольника совпадают с используемыми для F5.
    ID3D11DeviceContext* context = device_.Context();
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadowDebugVertexShader_.Get(), nullptr, 0);
    context->PSSetShader(skyPixelShader_.Get(), nullptr, 0);
    ID3D11Buffer* frame = frameConstants_.Get();
    context->PSSetConstantBuffers(0, 1, &frame);
    context->RSSetState(rasterizerSolid_.Get());
    context->OMSetDepthStencilState(debugDepthState_.Get(), 0);
    context->Draw(3, 0);
    // Объекты снова используют depth test и записывают глубину.
    // Состояние Device устанавливается через BeginFrame до вызова DrawSky;
    // используем эквивалентное состояние depth pass.
    context->OMSetDepthStencilState(shadowDepthState_.Get(), 0);
}

void Game::DrawScene(const FrameConstants& frame, bool capture)
{
    ID3D11DeviceContext* context = device_.Context();
    context->IASetInputLayout(inputLayout_.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertexShader_.Get(), /*pClassInstances=*/nullptr, 0);
    context->PSSetShader(capture ? environmentShader_.Get() : pixelShader_.Get(), nullptr, 0);
    if (capture) {
        auto* lights = streetLightBuffer_.Get();
        context->PSSetConstantBuffers(1, 1, &lights);
    }
    if (cityLoaded_) {
        auto* detail = cityDetail_.View();
        auto* sampler = cityDetail_.Sampler();
        context->PSSetShaderResources(10, 1, &detail);
        ID3D11ShaderResourceView* maps[std::tuple_size_v<decltype(groundMaps_)>];
        for (size_t i = 0; i < groundMaps_.size(); ++i) maps[i] = groundMaps_[i].View();
        context->PSSetShaderResources(12, static_cast<UINT>(std::size(maps)), maps);
        ID3D11ShaderResourceView* walls[] = {wallMaps_[0].Get(), wallMaps_[1].Get(), wallMaps_[2].Get()};
        context->PSSetShaderResources(33, 3, walls);
        auto* wallSampler = wallSampler_.Get();
        context->PSSetSamplers(6, 1, &wallSampler);
        context->PSSetSamplers(3, 1, &sampler);
    }
    ID3D11SamplerState* sampler = shadowSampler_.Get();
    context->PSSetSamplers(1, 1, &sampler);

    // VS и PS читают общий буфер кадра (b0).
    ID3D11Buffer* frameBuffer = frameConstants_.Get();
    context->VSSetConstantBuffers(/*StartSlot=*/0, /*NumBuffers=*/1, &frameBuffer);
    context->PSSetConstantBuffers(/*StartSlot=*/0, /*NumBuffers=*/1, &frameBuffer);

    // Wireframe (F3): отличается только FillMode; culling и depth — те же.
    context->RSSetState((wireframe_ && !capture ? rasterizerWireframe_ : rasterizerSolid_).Get());

    DrawStats captureStats {};
    DrawInstances(frame.viewProj, false, capture ? captureStats : sceneStats_, capture);
}

void Game::DrawShadowDebug()
{
    // Квадратные карты в ряд без растягивания при изменении размера окна.
    const float width = static_cast<float>(device_.Width());
    const float height = static_cast<float>(device_.Height());
    const float side = (std::min)(height, width / dsim::kCascadeCount);
    D3D11_VIEWPORT viewport {};
    viewport.Width = side * dsim::kCascadeCount;
    viewport.Height = side;
    viewport.TopLeftX = (width - viewport.Width) * 0.5f;
    viewport.TopLeftY = (height - side) * 0.5f;
    viewport.MaxDepth = 1.0f;
    ID3D11DeviceContext* context = device_.Context();
    context->RSSetViewports(1, &viewport);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shadowDebugVertexShader_.Get(), nullptr, 0);
    context->PSSetShader(shadowDebugPixelShader_.Get(), nullptr, 0);
    context->RSSetState(rasterizerSolid_.Get());
    context->OMSetDepthStencilState(debugDepthState_.Get(), 0);
    context->Draw(3, 0);
}

void Game::OnResize(uint32_t width, uint32_t height)
{
    if (profile1440_) return; // размер рендера фиксирован на время замера
    // Device пересоздаёт и backbuffer, и depth buffer под новый размер.
    const auto oldWidth = device_.Width(), oldHeight = device_.Height();
    device_.Resize(width, height);
    if (oldWidth != device_.Width() || oldHeight != device_.Height()) {
        temporalHistory_.Resize(device_);
        temporalFrame_ = 0;
        motionHistoryValid_ = false;
        shadowHistory_.Resize(device_);
    }
}

void Game::OnShutdown()
{
    // ImGui освобождает собственные GPU-ресурсы (шейдеры, буферы, атлас
    // шрифтов) — до остановки устройства.
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    // COM-ресурсы освободятся деструкторами ComPtr автоматически.
    device_.Shutdown();

    dsim::LogWrite(dsim::LogLevel::Info, "Game shutdown");
}

DirectX::XMMATRIX Game::MakeWorld(const DirectX::XMFLOAT3& position,
                                  float uniformScale)
{
    // Строковая конвенция: точка умножается на матрицы СЛЕВА направо:
    // p * Scale * Translation = «сначала отмасштабировать вокруг начала
    // координат, потом перенести в позицию». (В колумн-традиции порядок
    // был бы обратным: Translation * Scale.)
    return DirectX::XMMatrixMultiply(
        DirectX::XMMatrixScaling(uniformScale, uniformScale, uniformScale),
        DirectX::XMMatrixTranslation(position.x, position.y, position.z));
}

std::wstring Game::ExeDirectory()
{
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);

    const std::wstring fullPath(path);
    return fullPath.substr(0, fullPath.find_last_of(L"\\/") + 1); // с завершающим слэшем
}

} // namespace game
