cmake_minimum_required(VERSION 3.25)

# Phase 0.8 spike: UI sounds, HUD messages and the text-entry flag
# Throwaway; see src/spike.cpp and docs/FO4_RESEARCH.md.
project(MgSpike08 VERSION 0.8.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CommonLibF4 CONFIG REQUIRED)

add_library(MgSpike08 SHARED
    src/main.cpp
    src/spike.cpp
    src/spike.h
)

target_link_libraries(MgSpike08 PRIVATE CommonLibF4::CommonLibF4)
target_compile_options(MgSpike08 PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8 /EHsc)
target_compile_definitions(MgSpike08 PRIVATE _UNICODE UNICODE)
