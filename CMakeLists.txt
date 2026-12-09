cmake_minimum_required(VERSION 3.20)
project(PsMC LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(PsMC
    src/util.cpp
    src/json.cpp
    src/zip.cpp
    src/net.cpp
    src/auth.cpp
    src/mc.cpp
    src/modrinth.cpp
    src/ui.cpp
    src/app.cpp
)

target_compile_definitions(PsMC PRIVATE UNICODE _UNICODE NOMINMAX _CRT_SECURE_NO_WARNINGS
    _WIN32_WINNT=0x0A00)
target_link_libraries(PsMC PRIVATE
    user32 gdi32 shell32 shlwapi ole32 oleaut32 uuid
    d2d1 d3d11 dxgi dwrite winhttp windowscodecs dwmapi comdlg32)

if(MSVC)
    target_compile_options(PsMC PRIVATE /MT /W3 /utf-8)
    set_target_properties(PsMC PROPERTIES LINK_FLAGS "/SUBSYSTEM:WINDOWS")
endif()

set_target_properties(PsMC PROPERTIES OUTPUT_NAME "PsMC")
