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

    src/Engine/Core/App.cpp
    src/Engine/Core/Log.cpp
    src/Engine/Core/Time.cpp
    src/Engine/Core/Window.cpp

    src/Game/Game.cpp
)

# Исходники Engine/ и Game/ включаются как <Engine/Core/App.h>, <Game/Game.h>
target_include_directories(dsim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Win32 API. user32 (окна) и kernel32 (базовые вызовы) входят в стандартный
# набор линковки MSVC, но указываем явно — это самодокументируется.
target_link_libraries(dsim PRIVATE user32)

if(MSVC)
    # /W4    — все серьёзные предупреждения (требование Definition of Done, AGENTS.md)
    # /utf-8 — исходники в UTF-8 (кириллица в комментариях), иначе MSVC трактует
    #          их в кодировке системы и ругается C4819
    target_compile_options(dsim PRIVATE /W4 /utf-8)
endif()