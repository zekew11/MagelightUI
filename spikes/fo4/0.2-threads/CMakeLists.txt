cmake_minimum_required(VERSION 3.25)

# Phase 0.2 spike: thread model probe (Present hook, menu stack, stack facts)
# Throwaway; see src/main.cpp and docs/FO4_RESEARCH.md.
project(MgSpike02 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CommonLibF4 CONFIG REQUIRED)

add_library(MgSpike02 SHARED
    src/main.cpp
    src/probe.cpp
    src/probe.h
)

target_link_libraries(MgSpike02 PRIVATE CommonLibF4::CommonLibF4 dxgi.lib)
target_compile_options(MgSpike02 PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8 /EHsc)
target_compile_definitions(MgSpike02 PRIVATE _UNICODE UNICODE)
