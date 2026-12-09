cmake_minimum_required(VERSION 3.20)

# Read single source of truth version from ../VERSION
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION" GG_VERSION_RAW)
string(STRIP "${GG_VERSION_RAW}" GG_VERSION)
if(NOT GG_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+")
    set(GG_VERSION "1.0.0")
endif()
string(REPLACE "." ";" GG_VER_LIST "${GG_VERSION}")
list(GET GG_VER_LIST 0 GG_VER_MAJOR)
list(GET GG_VER_LIST 1 GG_VER_MINOR)
list(GET GG_VER_LIST 2 GG_VER_PATCH)

project(GGUsage VERSION ${GG_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Configure Windows resource file
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/res/GGUsage.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/GGUsage.rc"
    @ONLY
)

set(GG_SOURCES
    src/App/main.cpp
    src/Core/Json.cpp
    src/Core/Formatting.cpp
    src/Core/Diagnostics.cpp
    src/Core/ConfigStore.cpp
    src/Providers/Cursor/CursorAPI.cpp
    src/Providers/Cursor/CursorAuth.cpp
    src/Providers/Cursor/CursorProvider.cpp
    src/Providers/Antigravity/AntigravityCLIClient.cpp
    src/Providers/Antigravity/AntigravityLocalHistory.cpp
    src/Providers/Antigravity/AntigravityProvider.cpp
    src/Providers/Codex/CodexProvider.cpp
    src/State/AppState.cpp
    src/UI/DwmGlass.cpp
    src/UI/BrandIcon.cpp
    src/UI/TrayIcon.cpp
    src/UI/FloatingHudWindow.cpp
    src/UI/SettingsWindow.cpp
    src/Tools/SelfCheck.cpp
    src/Tools/Screenshot.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/GGUsage.rc"
)

add_executable(GGUsage WIN32 ${GG_SOURCES})

target_include_directories(GGUsage PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_definitions(GGUsage PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _WIN32_WINNT=0x0A00
    GGUSAGE_VERSION_STR="${GG_VERSION}"
    GGUSAGE_VERSION_WSTR=L"${GG_VERSION}"
)

if(MSVC)
    target_compile_options(GGUsage PRIVATE
        /W4
        /wd4100
        /wd4244
        /wd4267
        /utf-8
        /permissive-
        /Zc:__cplusplus
        $<$<CONFIG:Release>:/O2 /GL /Gy>
    )
    target_link_options(GGUsage PRIVATE
        /MANIFEST:NO
        $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>
    )
endif()

target_link_libraries(GGUsage PRIVATE
    d3d11
    dxgi
    d2d1
    dwrite
    dcomp
    dwmapi
    windowscodecs
    uxtheme
    winhttp
    winsqlite3
    crypt32
    bcrypt
    advapi32
    shell32
    comctl32
    comdlg32
    gdi32
    user32
    ole32
    uuid
    shlwapi
)
