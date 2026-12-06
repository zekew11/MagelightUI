cmake_minimum_required(VERSION 3.25)

# Phase 0.7 spike: Papyrus global natives through CommonLibF4 BindNativeMethod
# Throwaway; see src/main.cpp and docs/FO4_RESEARCH.md. data/ (the compiled scripts, compile.ps1) is deployed
# beside F4SE/ by build-spike.ps1.
project(MgSpike07 VERSION 0.7.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CommonLibF4 CONFIG REQUIRED)

add_library(MgSpike07 SHARED
    src/main.cpp
)

target_link_libraries(MgSpike07 PRIVATE CommonLibF4::CommonLibF4)
target_compile_options(MgSpike07 PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8 /EHsc)
target_compile_definitions(MgSpike07 PRIVATE _UNICODE UNICODE)
