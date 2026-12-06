cmake_minimum_required(VERSION 3.25)

# Phase 0.5 spike: controls through input-enable layers
# Throwaway; see src/spike.cpp and docs/FO4_RESEARCH.md.
project(MgSpike05 VERSION 0.5.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CommonLibF4 CONFIG REQUIRED)

add_library(MgSpike05 SHARED
    src/main.cpp
    src/spike.cpp
    src/spike.h
)

target_link_libraries(MgSpike05 PRIVATE CommonLibF4::CommonLibF4)
target_compile_options(MgSpike05 PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8 /EHsc)
target_compile_definitions(MgSpike05 PRIVATE _UNICODE UNICODE)
