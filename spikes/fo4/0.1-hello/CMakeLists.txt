cmake_minimum_required(VERSION 3.25)

# Phase 0.1 spike: hello-world F4SE plugin on the patched alandtse/CommonLibF4 port
# (ports/commonlibf4). Throwaway; see src/main.cpp and docs/FO4_RESEARCH.md.
project(MgSpike01 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CommonLibF4 CONFIG REQUIRED)

add_library(MgSpike01 SHARED
    src/main.cpp
    src/validate.cpp
    src/validate.h
)

target_link_libraries(MgSpike01 PRIVATE CommonLibF4::CommonLibF4 d3d11.lib dxgi.lib)
target_compile_options(MgSpike01 PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8 /EHsc)
target_compile_definitions(MgSpike01 PRIVATE _UNICODE UNICODE)
