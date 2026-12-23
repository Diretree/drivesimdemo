# ARCHITECTURE.md — архитектура движка

Документ описывает, **как устроен** движок и **почему приняты ключевые решения**.
Читается после `AGENTS.md` и `docs/PLAN.md`.

---

## 1. Высокоуровневая схема

```
┌─────────────────────────────────────────────────────────────┐
│                         Game (game)                         │
│   машина, город-логика, камера-режимы, HUD, управление      │
└──────────────────────────┬──────────────────────────────────┘
                           │ использует API
┌──────────────────────────▼──────────────────────────────────┐
│                        Engine (dsim)                        │
│                                                             │
│  ┌─────────┐  ┌──────────┐  ┌─────────┐  ┌──────────────┐  │
│  │  Core   │  │ Graphics │  │ Render  │  │    Scene     │  │
│  │ окно    │→ │ обёртка  │→ │ пассы   │→ │ сущности,    │  │
│  │ ввод    │  │ DX11     │  │ кадра   │  │ трансформы   │  │
│  │ время   │  │ буферы   │  │ свет    │  │ компоненты   │  │
│  │ логгер  │  │ пайплены │  │ тени    │  └──────────────┘  │
│  └─────────┘  └──────────┘  │ пост    │  ┌──────────────┐  │
│                             └─────────┘  │   Assets     │  │
│  ┌─────────┐                             │ меши, tex,   │  │
│  │ Physics │←────────────────────────────│ материалы    │  │
│  │ (M9)    │                             └──────────────┘  │
│  └─────────┘                                               │
└─────────────────────────────────────────────────────────────┘
                           │
              ┌────────────▼────────────┐
              │   DirectX 11 (система)  │
              │   d3d11.dll, dxgi.dll   │
              └─────────────────────────┘
```

## 2. Модули и ответственность

### `Engine/Core` — платформа
- **Window**: Win32-окно, цикл сообщений (message pump), resize, DPI.
- **Input**: состояние клавиш/мыши/геймпада (polling + события), захват курсора.
- **Time**: `QueryPerformanceCounter`, delta time, фиксированный timestep для физики.
- **Log**: `OutputDebugString` + файл, уровни (trace/info/warn/error).
- **App**: оркестратор — владеет окном, вводом, временем; даёт виртуальные `OnInit/OnUpdate/OnRender/OnShutdown`.

### `Engine/Graphics` — обёртка над DX11 (namespace `dsim::gfx`)
Здесь живёт **весь** код, знающий про COM-интерфейсы DX11. Выше (в Render/Scene) —
только наши типы, не `ID3D11*`.

- **Device**: создание устройства, swap chain, resize, проверка возможностей.
- **Buffer**: `VertexBuffer`, `IndexBuffer`, `ConstantBuffer` (ring buffer для constant'ов кадра).
- **Texture**: загрузка через stb_image, SRV, sampler states, mipmaps.
- **RenderTarget**: RTV/DSV, управление состояниями (OMSetRenderTargets и т.п.).
- **Shader**: загрузка скомпилированного HLSL-байнокда, reflection опционально.
- **Pipeline**: описание и кэш `InputLayout`, `BlendState`, `RasterizerState`, `DepthStencilState`, `VertexShader/PixelShader` комбо.
- **CommandList-обёртка**: обёртка над `ID3D11DeviceContext` с осмысленными методами
  (`DrawMesh`, `SetViewport`, `ClearRenderTarget`...).

**Правило**: если в коде выше `Graphics` появляется `ID3D11Device*` — это баг архитектуры.
Исключение: сам `Graphics` и инициализация.

### `Engine/Render` — конвейер кадра (namespace `dsim::render`)
- **FrameGraph** (упрощённый): список пассов, вычисляемый из настроек рендера
  (включены ли тени, пост и т.д.). На старте — не формальный FrameGraph, а простой
  класс `Renderer`, который вызывает пассы в правильном порядке.
- **Пассы** (каждый — отдельный класс/модуль):
  - `ShadowPass` (M5): depth из точки света в shadow map
  - `GeometryPass` (M7): G-buffer или forward-рендер непрозрачного
  - `SkyPass` (M6): небо
  - `LightingPass` (M7): освещение по G-buffer
  - `PostPass` (M7): bloom → SSAO → tonemap → FXAA
  - `PresentPass`: blit в swap chain
- **Camera**: позиция, ориентация, FOV; view/projection матрицы.
- **Light**: данные света (directional/point/spot), uniform-структура для шейдеров.

### `Engine/Scene` — данные сцены (namespace `dsim::scene`)
- **Entity**: id + список компонентов (простой ECS-подход, без фреймворка).
- **Transform**: position/rotation/scale, иерархия (parent), world matrix cache.
- **Компоненты**: `MeshRenderer` (mesh + material), `DirectionalLight`, `Camera` и т.д.
- **Scene**: контейнер сущностей; для рендера — список рендер-объектов (отбросить невидимое).

### `Engine/Assets` — загрузка ресурсов
- **MeshLoader**: наш формат `.dsmesh` + генераторы примитивов (код: cube, plane, sphere, cylinder).
- **TextureLoader**: PNG/JPG через stb_image.
- **MaterialSystem**: материалы = набор параметров + текстуры; позже — описание через данные.
- **AssetCache**: опциональный кэш по имени, чтобы не грузить дважды.

### `Engine/Physics` (M9)
- Минимальная Own-реализация: raycast-подвеска, sphere/AABB-коллизии против триверов/коров
  зданий. **Без** PhysX/Havok/Bullet — это учебный проект, пишем сами — это часть обучения.

## 3. Поток кадра

```
1. Input poll            (Core::Input)
2. Update simulation     (Game: физика машины с фикс. timestep, AI, логика)
3. Update scene          (Scene: world matrices, culling)
4. Begin frame           (Graphics: OMSetRenderTargets и т.п.)
5. Render passes         (Render: тени → геометрия → небо → свет → пост)
6. Present               (Graphics::SwapChain->Present)
7. End frame / stats     (Core::Time: FPS, frame time)
```

Пока всё однопоточно. Многопоточность — только после M8, и только если станет нужно.

## 4. Ключевые решения (и почему)

| # | Решение | Обоснование |
|---|---------|-------------|
| 1 | **Raw Win32 + DX11**, без фреймворков | Цель — обучение. DXLib/_sfml_ скрывают то, что нужно понять |
| 2 | **Один exe** (движок + игра) на старте | Меньше сложности сборки; разделение на libs — позже при необходимости |
| 3 | **CMake + VS2022 presets** | Кросс-платформенность инструментария, но генерация VS-проекта для отладки |
| 4 | **stb_image** как первая зависимость | Header-only, одна функция, учебный пример «как не надо» видеть в бою |
| 5 | **DirectXMath** | Входит в Windows SDK, оптимизирован под SIMD, стандарт де-факто для DX |
| 6 | **HDR-рендеринг через offscreen-таргет; backbuffer с fallback** | Изначально хотели R11G11B10F как flip-бэкбуфер, но драйвер отклонил его (`0x887A0001`). `Device` перебирает форматы-кандидаты и падает на R8G8B8A8_UNORM. Реальный HDR (для PBR в M4 и тонмаппинга в M7) будет делаться рендером в собственный offscreen-таргет (R16G16B16A16_FLOAT), а не через формат swap chain |
| 7 | **Forward → Deferred в M7** | Начать просто (forward), перейти на deferred когда пост-обработка потребует G-buffer |
| 8 | **Своя физика в M9** | Raycast-модель машины пишется за вечер и лучше объясняет физику, чем интеграция PhysX |
| 9 | **Namespace `dsim` / `game`** | Чёткая граница движок/игра, нет коллизий имён |
| 10 | **Шейдеры компилируются в build-time** (fxc из CMake) | Быстрее итерации, нет runtime-компиляции, бинарники не в git |
| 11 | **Row-vector конвенция + `#pragma pack_matrix(row_major)`** | DirectXMath хранит матрицы row-major и ожидает `mul(vector, matrix)`. HLSL по умолчанию пакует cbuffer-матрицы column-major, из-за чего шейдер видел транспонированную матрицу (геометрия схлопывалась — диагностика M2, тесты A–H). Выбрали `pack_matrix(row_major)` в шейдере, а не `XMMatrixTranspose` на CPU: код уже написан в row-vector традиции, транспонирование на CPU было бы скрытым workaround'ом. **Правило: любой матричный cbuffer в этом проекте читается только шейдерами с `pack_matrix(row_major)`** |

## 5. Формат меши `.dsmesh` (собственный, бинарный, little-endian)

```
Offset  Size  Field
0       4     magic: 'DSM1'
4       4     version: uint32 (текущий = 1)
8       4     vertexCount: uint32
12      4     indexCount: uint32
16      ...   vertices: [pos(3×f32), normal(3×f32), uv(2×f32)] × vertexCount
...   ...   indices: uint32 × indexCount
```

Простой, самодокументируемый, легко парсится. Позже (при необходимости) — можно добавить загрузчик glTF.

## 6. Структура shader-констант (пример, уточняется по мере роста)

```hlsl
// Per-frame
cbuffer FrameConstants : register(b0) {
    float4x4 view;
    float4x4 proj;
    float3   cameraPos;
    float    deltaTime;
    float3   sunDirection;
    float4   sunColor;
    float3   ambientColor;
    float    padding;
};

// Per-object
cbuffer ObjectConstants : register(b1) {
    float4x4 world;
    float4x4 worldInvTranspose; // для нормалей
    float4   materialColor;
    float    metallic;
    float    roughness;
    float    padding[2];
};
```

## 7. Что сознательно NOT делаем (и когда possibly вернёмся)

- ❌ ECS-фреймворк (EntityX и т.п.) — свой минимальный подход достаточен и понятнее
- ❌ Скриптовый язык (Lua) — C++ достаточно для этого масштаба
- ❌ Ресурс-стриминг с диска — все ассеты маленькие, грузим сразу при старте
- ❌ Многопоточность — преждевременна до M8
- ❌ Кроссплатформенность — Windows-only до Stretch-фазы
- ❌ Абстракция над графическим API — пока только DX11; Vulkan-бэкенд = stretch-цель

## 8. Точки расширения на будущее

- `Graphics/Device` — единственное место, где создаётся DX11-устройство: точка входа для
  Vulkan/DX12-бэкенда (если когда-нибудь решимся)
- `Render/FrameGraph`-like список пассов — лёгкий рефакторинг в настоящий FrameGraph при росте
- `Assets/MeshLoader` — интерфейс `IMeshLoader` позволяет добавить glTF-загрузчик без переделок