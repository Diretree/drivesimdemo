#pragma once

// Конкретное приложение симулятора.
// Текстурированная сцена, две камеры, нормали (F2), каркас (F3) и сравнение света (F4).

#include "Settings.h"
#include "FrameProfiler.h"
#include "TemporalHistory.h"
#include "ShadowHistory.h"
#include "Weather.h"
#include "TimeOfDaySystem.h"
#include "Atmosphere.h"

#include <Engine/Assets/CityData.h>
#include <Engine/Assets/Mesh.h>
#include <Engine/Assets/Material.h>
#include <Engine/Audio/EngineSound.h>
#include <Engine/Core/App.h>
#include <Engine/Core/Input.h>
#include <Engine/Graphics/Buffers.h>
#include <Engine/Graphics/Device.h>
#include <Engine/Graphics/Shaders.h>
#include <Engine/Graphics/Texture.h>
#include <Engine/Physics/DriveSimulation.h>
#include <Engine/Render/ShadowCascades.h>
#include <Engine/Render/SpotShadowPass.h>
#include <Engine/Scene/FreeCamera.h>
#include <Engine/Scene/OrbitCamera.h>

#include <DirectXMath.h>
#include <DirectXCollision.h>

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace game {

struct AtmosphereControls
{
    float fogHalfHeight = 55, mieG = 0.76f, shaftStrength = 1, bloomStrength = 0.20f;
    float manualEV = 0, minEV = -1.5f, maxEV = 0.75f, autoExposure = 1;
    float lightRate = 3, darkRate = 1, exposureDt = 0, resetExposure = 1;
    uint32_t pixelCount = 0;
    float bloomThreshold = 1.15f;
    float padding[2] {};
};

// Раскладка должна совпадать с mesh.hlsli (регистры по 16 байт).
struct FrameConstants // b0 — обновляется раз в кадр
{
    DirectX::XMMATRIX viewProj;  // offset 0, 64 байта
    DirectX::XMFLOAT3 cameraPosition; // offset 64, 12 байт
    float debugMode;                  // offset 76: 0 — свет, 1 — нормали
    DirectX::XMFLOAT3 toSun;
    float lightIntensity;
    DirectX::XMFLOAT3 lightColor;
    float usePbr;
    dsim::ShadowMatrices lightViewProj;
    dsim::CascadeLayout cascades;
    float shadowTexel;
    float pcfRadius;
    float contactLength;
    float contactThickness;
    DirectX::XMMATRIX invViewProj;
    DirectX::XMFLOAT3 skyAmbient;
    float daylight;
    float cloudsEnabled;
    float useAces;
    float bloomEnabled;
    float aaMode;
    float ssaoEnabled;
    float wetRoad;
    float rain;
    float rainTime;
    DirectX::XMFLOAT4 wind; // фаза, амплитуда, перенос облаков и доля грозовой облачности
    DirectX::XMFLOAT3 toLight;
    float shadowStrength;
    DirectX::XMFLOAT3 fogColor;
    float fogDensity;
    float lampPower, ambientScale, lunar, probeCapture;
    AtmosphereControls controls;
    DirectX::XMMATRIX currViewProjNoJitter;
    DirectX::XMMATRIX prevViewProjNoJitter;
    DirectX::XMFLOAT4 prevWind;
};

// Второй поток вершин: одна запись на экземпляр. Порядок строк и параметров
// соответствует InstanceInput в mesh.hlsli и input layout в Game.cpp.
struct InstanceData
{
    DirectX::XMMATRIX world;
    DirectX::XMMATRIX worldInvTranspose;
    DirectX::XMFLOAT4 baseColor;
    DirectX::XMFLOAT4 material;
    DirectX::XMFLOAT4 surface;
    DirectX::XMMATRIX prevWorld {};
};
static_assert(sizeof(FrameConstants) == 816);
static_assert(offsetof(FrameConstants, currViewProjNoJitter) == 672);
static_assert(offsetof(FrameConstants, prevViewProjNoJitter) == 736);
static_assert(offsetof(FrameConstants, prevWind) == 800);
static_assert(offsetof(FrameConstants, controls) == 608);
static_assert(offsetof(FrameConstants, toLight) == 560);
static_assert(offsetof(FrameConstants, fogColor) == 576);
static_assert(offsetof(FrameConstants, lampPower) == 592);
static_assert(sizeof(InstanceData) == 240);
static_assert(offsetof(InstanceData, prevWorld) == 176);
static_assert(offsetof(FrameConstants, cameraPosition) == 64);
static_assert(offsetof(FrameConstants, debugMode) == 76);
static_assert(offsetof(FrameConstants, toSun) == 80);
static_assert(offsetof(FrameConstants, lightIntensity) == 92);
static_assert(offsetof(FrameConstants, lightColor) == 96);
static_assert(offsetof(FrameConstants, usePbr) == 108);
static_assert(offsetof(FrameConstants, lightViewProj) == 112);
static_assert(offsetof(FrameConstants, cascades) == 368);
static_assert(offsetof(FrameConstants, shadowTexel) == 416);
static_assert(offsetof(FrameConstants, invViewProj) == 432);
static_assert(offsetof(FrameConstants, skyAmbient) == 496);
static_assert(offsetof(FrameConstants, daylight) == 508);
static_assert(offsetof(FrameConstants, cloudsEnabled) == 512);
static_assert(offsetof(FrameConstants, useAces) == 516);
static_assert(offsetof(FrameConstants, bloomEnabled) == 520);
static_assert(offsetof(FrameConstants, aaMode) == 524);
static_assert(offsetof(FrameConstants, ssaoEnabled) == 528);
static_assert(offsetof(FrameConstants, wetRoad) == 532);
static_assert(offsetof(InstanceData, worldInvTranspose) == 64);
static_assert(offsetof(InstanceData, baseColor) == 128);
static_assert(offsetof(InstanceData, material) == 144);
static_assert(offsetof(InstanceData, surface) == 160);

// Рендер-объект: меш + матрица мира + материал. Это минимальный «список сцены»:
// на один меш могут ссылаться несколько рендер-объектов (разные трансформации
// и материалы) — разделение «геометрия» (Mesh) и «экземпляр в сцене»
// (RenderObject). Объекты с общим мешем и текстурой объединяем в один вызов.
struct RenderObject
{
    const dsim::Mesh* mesh = nullptr;
    DirectX::XMMATRIX world = DirectX::XMMatrixIdentity();
    dsim::Material material;
    float maxDistance = 3600.0f; // мелкие детали скрываем раньше основной геометрии
    // У деталей одного здания общая граница переключения LOD.
    DirectX::BoundingBox lodBounds {{0, 0, 0}, {0, 0, 0}};
    // Для статической сцены рассчитываем один раз при загрузке.
    DirectX::BoundingBox bounds {};
    InstanceData instance {};
    int carNode = -1; // -1 — город, 0 — кузов, 1..4 — колёса
    float facadeDepthRatio = 0; // вынос от стены в единицах толщины детали
    enum class TreeLevel { kNone, kNear, kFar };
    TreeLevel treeLevel = TreeLevel::kNone;
    const dsim::Mesh* shadowLod = nullptr; // упрощённый силуэт для дальних каскадов
    uint32_t detailGroup = 0;
    uint32_t treeFrame = 0;
};

// Ось от входа к улице и размеры подхода в метрах.
struct Forecourt
{
    DirectX::XMFLOAT2 entrance, direction;
    float width, depth;
    bool school;

    DirectX::XMFLOAT2 At(float right, float outward) const
    {
        return {entrance.x + direction.x*outward - direction.y*right,
                entrance.y + direction.y*outward + direction.x*right};
    }
};

struct DrawStats
{
    uint32_t impostors = 0;
    uint32_t draws = 0;
    uint32_t vertices = 0;
    uint32_t instances = 0;
    uint32_t distant = 0;
    uint32_t outside = 0;
    uint32_t occludedGroups = 0;
    uint32_t occludedInstances = 0;
};

struct FacadeProbe
{
    DirectX::XMFLOAT4 wall; // центр XZ, полудлина, высота источника
    DirectX::XMFLOAT4 front; // наружная нормаль XZ, вынос стекла, высота стены
};
using FacadeProbes = std::array<FacadeProbe, 4>;

// b1 в street-lights.hlsli
struct StreetLights
{
    std::array<DirectX::XMFLOAT4, 8> lamps;
    struct LampAxis { DirectX::XMFLOAT3 direction; int shadowSlice = -1; };
    std::array<LampAxis, 8> lampAxes;
    FacadeProbes facades;
    DirectX::XMFLOAT4 headlightCenter; // между фарами, w — яркость
    DirectX::XMFLOAT4 forward;
    DirectX::XMFLOAT4 right;
    DirectX::XMFLOAT4 underbody; // центр днища, w — штатный клиренс
    DirectX::XMFLOAT4 footprint; // полуширина, полудлина, половины колеи и базы
    std::array<DirectX::XMMATRIX, dsim::SpotShadowPass::kCount> spotLightViewProj;
};
static_assert(sizeof(StreetLights) == 37 * 16);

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

    // Строит сцену: квартал города из данных OSM (M8) либо демо-сцену,
    // если файл данных недоступен (fallback — приложение остаётся рабочим).
    bool BuildScene();
    // Геометрия квартала в метрах и экземпляры повторяющихся секций.
    bool BuildCityScene(dsim::CityBlock& block);
    bool BuildRoadNetwork(const dsim::CityBlock& block, const dsim::Mesh* box);
    bool AddBuildingDetails(const dsim::CityBuilding& building, float height, const dsim::Mesh* box);
    void AddApproach(const DirectX::XMMATRIX& entrance, const dsim::Mesh* box);
    void AddStage(const dsim::CityGreenArea& area, const dsim::Mesh* box, float height);
    bool AddStreetDetails(const dsim::CityBlock& block, const dsim::Mesh* box,
                          const std::vector<const dsim::Mesh*>& roads);
    bool AddCrossing(const dsim::Mesh* box, float roadY);
    void UpdateStreetLights(const FrameConstants& frame);
    void AddStreetLamp(const dsim::Mesh* box, const DirectX::XMMATRIX& placement);
    // Демо-сцена M2–M7: земля 200×200, кубы, сферы, куб из файла .dsmesh.
    bool BuildDemoScene();
    // Загружает меш на GPU, запоминает в meshes_, возвращает указатель.
    // Владение за meshes_; рендер-объекты хранят невладеющие указатели.
    // nullptr — меш пуст или не залился (вызывающий решает: фатально ли это).
    const dsim::Mesh* AddMesh(std::unique_ptr<dsim::Mesh> mesh);
    bool InitShadowMap();
    void RenderShadowMap(const FrameConstants& frameConstants, bool spot = false);
    bool BakeTreeImpostors();
    void InitCarReflections();
    void RenderCarReflections(const FrameConstants& frame);
    void DrawScene(const FrameConstants& frame, bool capture = false);
    bool InitInstances();
    void SelectDetailLevels(const DirectX::XMFLOAT3& eye);
    void DrawInstances(const DirectX::XMMATRIX& viewProj, bool shadow, DrawStats& stats,
                       bool capture = false, bool coarseShadow = false,
                       const DirectX::XMFLOAT3* spotPosition = nullptr);
    void DrawLighting(const FrameConstants& frame, bool lightShadows);
    void DrawSky();
    void DrawPostProcess(ID3D11ShaderResourceView* scene);
    void DrawRain();
    void DrawVolume();
    bool InitExposure(const std::wstring& shaderDir);
    void UpdateExposure();
    void DrawBloom();
    void DrawSsao();
    void DrawShadowDebug();
    void DrawGeometryDebug();

    // Читает ввод и двигает активную камеру (F1 — режим, F2/F3 — отладка).
    void HandleCameraInput(float deltaTime);
    bool BuildCar();
    void UpdateCar(float deltaTime);
    void UpdateSound(const dsim::CarPose& pose, bool accelerating, float deltaTime);
    void UpdateTireMarks(const dsim::CarPose& pose);
    void UpdateDrivingCamera(const dsim::CarPose& pose, float deltaTime);
    void SetCityView(const DirectX::XMFLOAT3& eye, float yaw, float pitch);
    void ProfileCity(float deltaTime);

    // Отладочный UI (Dear ImGui): инициализация после создания устройства
    // и панель поверх кадра (клавиша ` — показать/скрыть).
    bool InitDebugUI();
    void DrawDebugUI();
    void DrawDrivingHud();

    // Меню по ESC (M12): ввод паузы и переназначение клавиш, окна меню.
    // Вызывается из OnUpdate до остального игрового ввода.
    void HandleMenu(float deltaTime);
    void DrawMenu();
    // Запись settings.ini рядом с exe (вызывается при любом изменении).
    void SaveUserSettings() const;

    // Удобная трансформация: масштаб вокруг начала координат, затем перенос.
    static DirectX::XMMATRIX MakeWorld(const DirectX::XMFLOAT3& position,
                                       float uniformScale);

    // Папка с exe — от неё считаем пути к шейдерам и ассетам.
    static std::wstring ExeDirectory();

    dsim::gfx::Device device_;
    dsim::gfx::VertexShader vertexShader_;
    dsim::gfx::PixelShader pixelShader_;
    dsim::gfx::PixelShader lightingPixelShader_;
    dsim::gfx::PixelShader environmentShader_;
    dsim::ComPtr<ID3D11ShaderResourceView> environmentView_;
    FacadeProbes facades_ {};
    dsim::ComPtr<ID3D11ShaderResourceView> facadeView_;
    std::array<dsim::ComPtr<ID3D11RenderTargetView>, 6 * std::tuple_size_v<FacadeProbes>> facadeFaces_;
    DirectX::XMFLOAT3 facadeSun_ {};
    float facadePower_ = -1, facadeWetness_ = -1, facadeStorm_ = -1;
    std::array<dsim::ComPtr<ID3D11RenderTargetView>, 6> environmentFaces_;
    dsim::ComPtr<ID3D11DepthStencilView> environmentDepth_;
    UINT nextFace_ = 0;
    bool environmentReady_ = false;
    DirectX::XMFLOAT3 probePosition_ {};
    DirectX::XMFLOAT3 probeSun_ {};
    float probeStorm_ = 0;
    float probeWetness_ = 0;
    float probeTravel_ = 0;
    float probeClouds_ = 0;
    dsim::gfx::PixelShader skyPixelShader_;
    Atmosphere atmosphere_;
    dsim::gfx::PixelShader postPixelShader_;
    dsim::gfx::VertexShader rainVertexShader_;
    dsim::gfx::PixelShader rainPixelShader_;
    dsim::ComPtr<ID3D11BlendState> rainBlend_;
    dsim::gfx::PixelShader volumeShader_, volumeResolveShader_;
    dsim::ComPtr<ID3D11BlendState> volumeBlend_;
    dsim::gfx::ComputeShader histogramShader_, exposureShader_;
    dsim::ComPtr<ID3D11UnorderedAccessView> histogramUav_, exposureUav_;
    dsim::ComPtr<ID3D11ShaderResourceView> exposureView_;
    AtmosphereControls controls_;
    float fogMultiplier_ = 1;
    bool autoExposure_ = true;
    dsim::gfx::PixelShader bloomExtractShader_;
    dsim::gfx::PixelShader bloomBlurShader_;
    dsim::gfx::VertexShader shadowVertexShader_;
    dsim::gfx::PixelShader foliageShadow_;
    dsim::gfx::VertexShader impostorVertex_;
    dsim::gfx::PixelShader impostorPixel_, impostorShadow_, impostorBake_;
    dsim::ComPtr<ID3D11ShaderResourceView> treeColor_, treeNormal_;
    dsim::ComPtr<ID3D11SamplerState> treeSampler_;
    static constexpr uint32_t kTreeVariants = 3;
    std::array<DirectX::XMFLOAT4, 2*kTreeVariants> treeFrames_ {};
    std::vector<const RenderObject*> impostors_;
    bool treeImpostors_ = true;
    dsim::gfx::Texture sprig_, sprigDetail_;
    struct TreeTextures { dsim::gfx::Texture wood, leaves; };
    TreeTextures poplarMaps_, birchMaps_;
    dsim::gfx::VertexShader shadowDebugVertexShader_;
    dsim::gfx::PixelShader shadowDebugPixelShader_;
    dsim::gfx::PixelShader geometryDebugPixelShader_;
    dsim::gfx::PixelShader ssaoPixelShader_;
    dsim::gfx::InputLayout inputLayout_;
    // Текстуры принадлежат Game и переживают материалы в renderObjects_.
    dsim::gfx::Texture checkerTexture_;
    dsim::gfx::Texture stripesTexture_;
    dsim::gfx::Texture cityDetail_;
    std::array<dsim::gfx::Texture, 12> groundMaps_; // четыре набора: цвет, нормали, ARM
    std::array<dsim::ComPtr<ID3D11ShaderResourceView>, 3> wallMaps_;
    dsim::ComPtr<ID3D11SamplerState> wallSampler_;
    dsim::gfx::Texture plateTexture_;
    dsim::gfx::ConstantBuffer frameConstants_;  // b0: камера, режим и свет
    dsim::gfx::ConstantBuffer streetLightBuffer_;
    struct StreetLamp { DirectX::XMFLOAT3 position; DirectX::XMFLOAT4 axis; };
    std::vector<StreetLamp> lamps_;
    dsim::ComPtr<ID3D11Buffer> instanceBuffer_;
    // Непрерывные участки renderObjects_ с общей границей переключения LOD.
    struct DetailGroup
    {
        RenderObject* first;
        size_t count;
        DirectX::BoundingBox bounds;
    };
    struct OcclusionWall
    {
        DirectX::XMFLOAT2 a, b;
        float top;
        DirectX::BoundingBox bounds;
    };
    std::vector<OcclusionWall> walls_;
    DirectX::XMFLOAT3 sceneEye_ {};
    bool occlusion_ = true;
    std::vector<DetailGroup> detailGroups_;
    std::vector<const RenderObject*> nearby_;
    std::vector<const RenderObject*> visible_;
    DrawStats sceneStats_, shadowStats_;
    dsim::SpotShadowPass spotPass_;
    bool spotShadows_ = true;
    bool culling_ = true;
    TimeOfDaySystem clock_;
    EnvironmentState environment_ {};
    dsim::ComPtr<ID3D11Texture2D> shadowTexture_;
    std::array<dsim::ComPtr<ID3D11DepthStencilView>, dsim::kCascadeCount> shadowDepthViews_;
    dsim::ComPtr<ID3D11ShaderResourceView> shadowResourceView_;
    dsim::ComPtr<ID3D11SamplerState> shadowSampler_;
    dsim::ComPtr<ID3D11RasterizerState> shadowRasterizer_;
    dsim::ComPtr<ID3D11DepthStencilState> shadowDepthState_;
    dsim::ComPtr<ID3D11DepthStencilState> debugDepthState_;

    // Два состояния растеризатора: залитое (с отбраковкой задних граней)
    // и wireframe. Переключение — F3.
    dsim::ComPtr<ID3D11RasterizerState> rasterizerSolid_;
    dsim::ComPtr<ID3D11RasterizerState> rasterizerWireframe_;

    dsim::Input input_;
    dsim::OrbitCamera orbitCamera_;
    dsim::FreeCamera freeCamera_;
    dsim::FreeCamera streetStart_;
    enum class CameraMode { kOrbit, kFree, kChase, kHood };
    CameraMode cameraMode_ = CameraMode::kOrbit;
    bool Driving() const { return cameraMode_ == CameraMode::kChase || cameraMode_ == CameraMode::kHood; }
    std::unique_ptr<dsim::DriveSimulation> simulation_;
    dsim::EngineSound engineSound_;
    std::vector<DirectX::XMFLOAT2> soundTrees_;

    // --- Меню и настройки (M12) ---
    bool menuOpen_ = false;     // ESC-меню; пока открыто, мир на паузе
    bool settingsOpen_ = false; // окно «Настройки» внутри меню
    int rebinding_ = -1;        // действие, ожидающее клавишу (-1 — нет)
    GameSettings settings_;     // громкость и привязки клавиш (settings.ini)
    std::vector<RenderObject*> carParts_;
    std::vector<RenderObject*> tireMarks_;
    size_t nextMark_ = 0;
    std::array<DirectX::XMFLOAT2, 4> markStart_ {};
    std::array<bool, 4> marking_ {};
    float roadY_ = 0;
    bool snapCamera_ = true;
    float chaseYaw_ = 0;
    float lookAround_ = 0;
    bool inspectCar_ = false;
    bool showRenderSettings_ = false;
    struct MapBuilding
    {
        std::vector<DirectX::XMFLOAT2> ring;
        DirectX::BoundingBox bounds;
    };
    std::vector<MapBuilding> mapBuildings_;
    std::vector<std::vector<DirectX::XMFLOAT2>> mapPaths_;
    std::vector<dsim::CityPolyline> streets_;
    std::vector<dsim::CityPolyline> approaches_;
    std::vector<Forecourt> forecourts_;
    std::vector<DirectX::XMFLOAT2> boundary_;
    float signalTime_ = 0;
    bool handbrake_ = false;

    // Меши храним как unique_ptr: Mesh не копируется (внутри ComPtr),
    // но перемещается — vector<unique_ptr> безопасный контейнер.
    // Владение здесь, рендер-объекты ссылаются на меши указателями.
    std::vector<std::unique_ptr<dsim::Mesh>> meshes_;
    std::vector<RenderObject> renderObjects_;

    bool wireframe_ = false;
    bool debugNormals_ = false;
    bool usePbr_ = true;
    bool debugShadow_ = false;
    bool debugGeometry_ = false;
    bool ssaoEnabled_ = true;
    bool cloudsEnabled_ = true;
    Weather weather_;
    float rainTime_ = 0;
    float windPhase_ = 0;
    bool motionHistoryValid_ = false;
    DirectX::XMMATRIX prevViewProjNoJitter_ {};
    DirectX::XMFLOAT4 prevWind_ {};
    double cloudTravel_ = 0; // перенос облаков в метрах, без сброса фазы ветра
    bool useAces_ = true;
    bool volumeEnabled_ = true;
    bool bloomEnabled_ = true;
    bool fxaaEnabled_ = true;
    bool shadowsEnabled_ = true;
    // Квартал города загружен (M8): влияет на стартовые позиции/клип-диапазон
    // камер и на скорость свободной камеры. Атрибуция ODbL для панели ImGui.
    bool cityLoaded_ = false;
    std::string cityCopyright_;
    bool screenshotRequested_ = false; // тестовый флаг --screenshot (см. OnInit)
    bool screenshotExit_ = false;
    bool shadowSeries_ = false;
    bool shadowSeriesMove_ = false;
    unsigned int shadowSeriesFrame_ = 0;
    bool captureUi_ = false;
    bool debugUiVisible_ = true;       // отладочная панель ImGui (клавиша `)

    // --profile-city: обзор и два пролёта по одной и той же оси OSM.
    bool profiling_ = false;
    FrameProfiler profiler_;
    TemporalHistory temporalHistory_;
    ShadowHistory shadowHistory_;
    bool stableShadows_ = true;
    bool contactShadows_ = true;
    bool shadowPcf_ = true;
    float shadowDeltaTime_ = 1.f / 144.f;
    uint64_t temporalFrame_ = 0;
    bool taaEnabled_ = true;
    bool temporalMaskDebug_ = false;
    int temporalCameraMode_ = -1;
    DirectX::XMFLOAT3 temporalCameraPosition_ {};
    DirectX::XMFLOAT2 temporalProjectionScale_ {};
    bool measureFrame_ = false;
    bool profileTrees_ = false;
    bool profileSchool_ = false;
    bool fullShadowGeometry_ = false;
    bool startAtSber_ = false;
    bool shadowReference_ = false;
    float shadowReferenceDistance_ = 80.f;
    bool startAtAvenue_ = false;
    bool profileDrive_ = false;
    bool profileView_ = false;
    bool profile1440_ = false;
    bool profileVsync_ = false;
    std::vector<DirectX::XMFLOAT2> route_;
    std::vector<float> frameTimes_;
    int profilePhase_ = 0;
    float phaseTime_ = 0;
    uint64_t profileDraws_ = 0;
    uint64_t profileSceneDraws_ = 0;
    uint64_t profileOccludedGroups_ = 0;
    uint64_t profileOccludedInstances_ = 0;
    uint64_t profileVertices_ = 0;
    uint64_t profileShadowVertices_ = 0;

    // Счётчики FPS: заголовок обновляем раз в 0.5 секунды.
    float fpsTimer_ = 0.0f;
    uint32_t frameCounter_ = 0;
    float currentFps_ = 0.0f; // для отображения в панели ImGui
};

} // namespace game
