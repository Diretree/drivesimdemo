cmake_minimum_required(VERSION 3.21)

project(dsim
    VERSION 0.1.0
    DESCRIPTION "Educational 3D engine and city driving simulator (DirectX 11)"
    LANGUAGES CXX
)

# ---------------------------------------------------------------------------
# Глобальные настройки
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Цель dsim: движок и игра в одном исполняемом файле (см. docs/ARCHITECTURE.md)
# ---------------------------------------------------------------------------
add_executable(dsim
    src/main.cpp

    src/Engine/Assets/CityData.cpp
    src/Engine/Assets/Mesh.cpp
    src/Engine/Assets/MeshFactory.cpp
    src/Engine/Assets/MeshIO.cpp
    src/Engine/Audio/EngineSound.cpp
    src/Engine/Core/App.cpp
    src/Engine/Core/CrashHandler.cpp
    src/Engine/Core/Input.cpp
    src/Engine/Core/Log.cpp
    src/Engine/Core/Time.cpp
    src/Engine/Core/Window.cpp
    src/Engine/Graphics/Buffers.cpp
    src/Engine/Graphics/Device.cpp
    src/Engine/Graphics/Shaders.cpp
    src/Engine/Graphics/Texture.cpp
    src/Engine/Render/ShadowCascades.cpp
    src/Engine/Render/TemporalSampling.cpp
    src/Engine/Scene/Camera.cpp
    src/Engine/Scene/FreeCamera.cpp
    src/Engine/Scene/OrbitCamera.cpp

    src/Game/Game.cpp
    src/Game/Atmosphere.cpp
    src/Game/TimeOfDaySystem.cpp
    src/Game/FrameProfiler.cpp
    src/Game/TemporalHistory.cpp
    src/Game/ShadowHistory.cpp
    src/Game/Car.cpp
    src/Game/CarReflections.cpp
    src/Game/DrivingHud.cpp
    src/Game/Menu.cpp
    src/Game/Settings.cpp
    src/Game/CityDetails.cpp
    src/Game/RoadNetwork.cpp
    src/Game/Vegetation.cpp
    src/Game/SceneInstances.cpp
    src/Game/TreeImpostors.cpp
)

# Исходники Engine/ и Game/ включаются как <Engine/Core/App.h>, <Game/Game.h>
target_include_directories(dsim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(dsim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb)
# nlohmann/json подключается как <nlohmann/json.hpp> (single-header, MIT,
# third_party/nlohmann): корень include-пути — third_party, чтобы префикс
# каталога библиотеки остался в пути.
target_include_directories(dsim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

# ---------------------------------------------------------------------------
# Dear ImGui v1.93.1 (third_party/imgui, лицензия MIT) — отладочный UI
# рендера. Отдельная статическая библиотека: чужой код компилируем как есть,
# не смешивая с настройками целей проекта.
add_library(imgui STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_dx11.cpp
    third_party/imgui/backends/imgui_impl_win32.cpp)
target_include_directories(imgui PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/backends)
# Backend'ы используют DX11-устройство и Win32 API.
target_link_libraries(imgui PUBLIC d3d11 user32)
if(MSVC)
    # /W3 вместо /W4: сторонний код не «чистим» под наши требования (AGENTS.md),
    # но предупреждения компилятора не скрываем полностью.
    target_compile_options(imgui PRIVATE /W3 /utf-8)
endif()
target_link_libraries(dsim PRIVATE imgui)

# PhysX: исходники фиксированной ревизии, статическая сборка без CUDA.
include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(physxsdk
    URL https://codeload.github.com/NVIDIA-Omniverse/PhysX/tar.gz/f87feb8a733d81fe168e427656bdcc11be104187
    URL_HASH SHA256=aff4f9f48ee18130bac6083d46bb712c46f9431b107c9f46eb08510823982424
    SOURCE_SUBDIR physx)
function(add_physx_sdk)
    # SDK задаёт /std:c++14 и /WX. Ограничиваем стандарт этой областью:
    # в C++20 побитовые операции его enum вызывают C5054.
    set(CMAKE_CXX_STANDARD 14)
    set(PX_GENERATE_GPU_PROJECTS OFF)
    set(PX_GENERATE_STATIC_LIBRARIES ON)
    FetchContent_MakeAvailable(physxsdk)
endfunction()
add_physx_sdk()
add_library(driving STATIC
    src/Engine/Physics/DriveSimulation.cpp
    src/Engine/Physics/Wheel.h)
target_include_directories(driving PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_options(driving PRIVATE /W4 /utf-8)
target_compile_definitions(driving PRIVATE PX_PHYSX_STATIC_LIB)
target_link_libraries(driving PRIVATE physx_lib)
target_link_libraries(dsim PRIVATE driving)

# Библиотеки Windows SDK:
#   d3d11 — API DirectX 11, dxgi — swap chain и адаптеры, user32 — окна.
target_link_libraries(dsim PRIVATE d3d11 dxgi user32 xaudio2 ole32)

if(MSVC)
    # /W4    — все серьёзные предупреждения (требование Definition of Done, AGENTS.md)
    # /utf-8 — исходники в UTF-8 (кириллица в комментариях), иначе MSVC трактует
    #          их в кодировке системы и ругается C4819
    target_compile_options(dsim PRIVATE /W4 /utf-8)
endif()

# ---------------------------------------------------------------------------
# Шейдеры: HLSL -> .cso через fxc.exe (Windows SDK), кастом-таргет 'shaders'
# ---------------------------------------------------------------------------
set(SHADER_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/shaders)
set(SHADER_BIN_DIR ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_BIN_DIR})

# Ищем fxc.exe: сначала по версии SDK, известной CMake (VS-генератор её знает),
# затем глобальным поиском по папке Windows Kits.
set(FXC_EXE "")
if(DEFINED CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION)
    set(_fxc_candidate
        "C:/Program Files (x86)/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64/fxc.exe")
    if(EXISTS "${_fxc_candidate}")
        set(FXC_EXE "${_fxc_candidate}")
    endif()
endif()
if(NOT FXC_EXE)
    file(GLOB _fxc_candidates "C:/Program Files (x86)/Windows Kits/10/bin/*/x64/fxc.exe")
    if(_fxc_candidates)
        list(SORT _fxc_candidates)
        list(GET _fxc_candidates -1 FXC_EXE) # последний = самая новая версия
    endif()
endif()
if(NOT FXC_EXE)
    message(FATAL_ERROR "fxc.exe (Windows SDK shader compiler) not found")
endif()
message(STATUS "Using fxc: ${FXC_EXE}")

# Имена шейдеров без расширения. Соглашение об именовании: имя.vert.hlsl /
# имя.frag.hlsl (см. AGENTS.md). Профиль компиляции — по суффиксу.
# M2: triangle.vert/frag заменены на mesh.vert/mesh.frag (шейдеры сцены).
set(SHADER_NAMES mesh.vert mesh.frag lighting.frag shadow.vert foliage-shadow.frag shadow-debug.vert shadow-debug.frag
                 impostor.vert impostor.frag impostor-shadow.frag impostor-bake.frag
                 sky.frag post.frag bloom-extract.frag bloom-blur.frag geometry-debug.frag ssao.frag
                 city-detail.frag rain.vert rain.frag environment.frag temporal.frag
                 transmittance.frag multiple.frag sky-view.frag ibl.frag
                 volume.frag volume-resolve.frag histogram.comp exposure.comp)
set(SHADER_BLOBS "")
foreach(shader_name ${SHADER_NAMES})
    if(shader_name MATCHES "\\.vert$")
        set(shader_profile vs_5_0)
    elseif(shader_name MATCHES "\\.comp$")
        set(shader_profile cs_5_0)
    else()
        set(shader_profile ps_5_0)
    endif()

    set(shader_blob ${SHADER_BIN_DIR}/${shader_name}.cso)
    add_custom_command(
        OUTPUT ${shader_blob}
        # /Zi — отладочная информация (видна в RenderDoc);
        # /E main — имя шейдерной функции-входа.
        COMMAND ${FXC_EXE} /nologo /Zi /E main /T ${shader_profile}
                /Fo ${shader_blob} ${SHADER_SRC_DIR}/${shader_name}.hlsl
        DEPENDS ${SHADER_SRC_DIR}/${shader_name}.hlsl
                ${SHADER_SRC_DIR}/mesh.hlsli ${SHADER_SRC_DIR}/sky.hlsli ${SHADER_SRC_DIR}/surface.hlsli
                ${SHADER_SRC_DIR}/atmosphere.hlsli ${SHADER_SRC_DIR}/cube.hlsli
                ${SHADER_SRC_DIR}/volume.hlsli
                ${SHADER_SRC_DIR}/impostor.hlsli
                ${SHADER_SRC_DIR}/exposure.hlsli
        COMMENT "fxc: ${shader_name}.hlsl -> ${shader_name}.cso"
        VERBATIM)
    list(APPEND SHADER_BLOBS ${shader_blob})
endforeach()

# Копируем даже при изменении только HLSL: в этом случае линковки exe может не быть.
add_custom_target(shaders
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:dsim>/shaders
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SHADER_BLOBS} $<TARGET_FILE_DIR:dsim>/shaders
    DEPENDS ${SHADER_BLOBS}
    VERBATIM)
add_dependencies(dsim shaders)

add_custom_target(dsim_assets ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/assets $<TARGET_FILE_DIR:dsim>/assets
    COMMENT "Copy assets to output directory")
add_dependencies(dsim dsim_assets)

# Проверка матриц не требует окна или графического устройства.
include(CTest)
if(BUILD_TESTING)
    add_executable(time_of_day_test tests/TimeOfDayTest.cpp src/Game/TimeOfDaySystem.cpp)
    target_include_directories(time_of_day_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_options(time_of_day_test PRIVATE /W4 /utf-8)
    add_test(NAME TimeOfDay COMMAND time_of_day_test)
    add_executable(shadow_cascades_test
        tests/ShadowCascadesTest.cpp
        src/Engine/Render/ShadowCascades.cpp)
    target_include_directories(shadow_cascades_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_options(shadow_cascades_test PRIVATE /W4 /utf-8)
    add_test(NAME ShadowCascades COMMAND shadow_cascades_test)
    add_executable(temporal_sampling_test
        tests/TemporalSamplingTest.cpp
        src/Engine/Render/TemporalSampling.cpp)
    target_include_directories(temporal_sampling_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_options(temporal_sampling_test PRIVATE /W4 /utf-8)
    add_test(NAME TemporalSampling COMMAND temporal_sampling_test)
    add_executable(driving_test tests/DrivingTest.cpp)
    target_link_libraries(driving_test PRIVATE driving)
    add_test(NAME Driving COMMAND driving_test)
    add_executable(sound_frame_test tests/SoundFrameTest.cpp)
    target_include_directories(sound_frame_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_options(sound_frame_test PRIVATE /W4 /utf-8)
    add_test(NAME SoundFrame COMMAND sound_frame_test)
    add_executable(road_network_test tests/RoadNetworkTest.cpp src/Engine/Assets/CityData.cpp src/Engine/Core/Log.cpp)
    target_include_directories(road_network_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
    target_compile_options(road_network_test PRIVATE /W4 /utf-8)
    target_link_libraries(road_network_test PRIVATE driving)
    add_test(NAME RoadNetwork COMMAND road_network_test WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
endif()
