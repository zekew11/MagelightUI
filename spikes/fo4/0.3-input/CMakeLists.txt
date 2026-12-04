cmake_minimum_required(VERSION 3.25)

# Phase 0.3 spike: input pipeline probe (raw input, window messages, device Poll, receivers)
# Throwaway; see src/main.cpp and docs/FO4_RESEARCH.md.
project(MgSpike03 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CommonLibF4 CONFIG REQUIRED)

add_library(MgSpike03 SHARED
    src/main.cpp
    src/probe.cpp
    src/probe.h
)

target_link_libraries(MgSpike03 PRIVATE CommonLibF4::CommonLibF4)
target_compile_options(MgSpike03 PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8 /EHsc)
target_compile_definitions(MgSpike03 PRIVATE _UNICODE UNICODE)
