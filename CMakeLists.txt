cmake_minimum_required(VERSION 3.20)
project(TLOU1_Trainer LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "This project targets 64-bit Windows only.")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Configure for x64 (e.g. -A x64 with Visual Studio generators).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(TRAINER_REQUIRE_ADMIN "Embed a manifest asking for administrator rights" ON)

include(FetchContent)
set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.5)
FetchContent_Declare(json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz)
FetchContent_MakeAvailable(imgui json)

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_definitions(imgui PUBLIC IMGUI_DEFINE_MATH_OPERATORS)

add_executable(TLOU1_Trainer
    src/main.cpp
    src/process.cpp
    src/offsets.cpp
    src/cheats.cpp
    src/esp.cpp
    src/spawner.cpp
    src/overlay.cpp)

target_compile_definitions(TLOU1_Trainer PRIVATE
    WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_link_libraries(TLOU1_Trainer PRIVATE
    imgui nlohmann_json::nlohmann_json d3d11 dxgi d3dcompiler dwmapi)

if(MSVC)
    target_compile_options(TLOU1_Trainer PRIVATE /utf-8 /W4 /permissive-)
    if(TRAINER_REQUIRE_ADMIN)
        target_link_options(TLOU1_Trainer PRIVATE
            "/MANIFESTUAC:level='requireAdministrator' uiAccess='false'")
    endif()
endif()

add_custom_command(TARGET TLOU1_Trainer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_SOURCE_DIR}/config.json $<TARGET_FILE_DIR:TLOU1_Trainer>/config.json)
