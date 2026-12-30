cmake_minimum_required(VERSION 3.24)

project(VolRoute VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
    message(FATAL_ERROR "VolRoute only supports Windows.")
endif()

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/W4 /permissive- /utf-8 /Zc:__cplusplus)
    add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

option(VOLROUTE_BUILD_TESTS "Build unit tests and end-to-end test tools" ON)

include(FetchContent)
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(nlohmann_json)

add_library(volroute_core STATIC
    src/core/AppCatalog.cpp
    src/core/Config.cpp
    src/core/DeviceIdCodec.cpp
    src/core/Localization.cpp
    src/core/RuleSync.cpp
    src/core/Text.cpp
    src/core/VolumeCurve.cpp
)
target_include_directories(volroute_core PUBLIC src)
target_link_libraries(volroute_core PUBLIC nlohmann_json::nlohmann_json)

add_library(volroute_audio STATIC
    src/audio/AudioService.cpp
)
target_link_libraries(volroute_audio PUBLIC volroute_core ole32)

add_library(volroute_platform STATIC
    src/platform/AppPaths.cpp
    src/platform/AutoStart.cpp
    src/platform/GlyphIcon.cpp
    src/platform/Processes.cpp
    src/platform/SystemTheme.cpp
    src/platform/TrayIcon.cpp
    src/platform/TrayWheelHook.cpp
)
target_link_libraries(volroute_platform PUBLIC volroute_core shell32 ole32 advapi32 version gdi32 user32)

add_library(volroute_ui_logic STATIC
    src/ui/Layout.cpp
    src/ui/Theme.cpp
)
target_link_libraries(volroute_ui_logic PUBLIC volroute_core volroute_platform d2d1)
target_compile_definitions(volroute_ui_logic PUBLIC _WIN32_WINNT=0x0A00 WINVER=0x0A00)

add_library(volroute_ui STATIC
    src/ui/FlyoutWindow.cpp
    src/ui/OsdWindow.cpp
)
target_link_libraries(volroute_ui PUBLIC volroute_ui_logic volroute_platform d2d1 dwrite windowscodecs dwmapi gdi32 user32)
target_compile_definitions(volroute_ui PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)

enable_language(RC)
add_executable(VolRoute WIN32
    src/main.cpp
    src/app/App.cpp
    src/app/TestChannel.cpp
    src/res/VolRoute.rc
)
target_link_libraries(VolRoute PRIVATE volroute_ui volroute_audio volroute_platform volroute_core)
target_compile_definitions(VolRoute PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
# The manifest is embedded through VolRoute.rc; stop the linker from generating a second one.
target_link_options(VolRoute PRIVATE /MANIFEST:NO)

if(VOLROUTE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests/unit)
    add_subdirectory(tests/e2e)
endif()
