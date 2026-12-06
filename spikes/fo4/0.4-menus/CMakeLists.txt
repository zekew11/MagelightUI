cmake_minimum_required(VERSION 3.25)

# Phase 0.4 spike: menus and cursor (an engine menu with an AS3 movie, CursorMenu, MenuCursor, flags)
# Throwaway; see src/spike.cpp and docs/FO4_RESEARCH.md. data/ is deployed beside F4SE/ by build-spike.ps1.
project(MgSpike04 VERSION 0.4.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CommonLibF4 CONFIG REQUIRED)

add_library(MgSpike04 SHARED
    src/main.cpp
    src/spike.cpp
    src/spike.h
)

target_link_libraries(MgSpike04 PRIVATE CommonLibF4::CommonLibF4)
target_compile_options(MgSpike04 PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8 /EHsc)
target_compile_definitions(MgSpike04 PRIVATE _UNICODE UNICODE)
