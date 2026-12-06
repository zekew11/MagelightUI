cmake_minimum_required(VERSION 3.25)

# NG spike: checks the seam's addresses on Next-Gen 1.10.984 (read only; docs in src/main.cpp).
project(MgSpikeNG VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CommonLibF4 CONFIG REQUIRED)

add_library(MgSpikeNG SHARED
    src/main.cpp
)

target_link_libraries(MgSpikeNG PRIVATE CommonLibF4::CommonLibF4)
target_compile_options(MgSpikeNG PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8 /EHsc)
target_compile_definitions(MgSpikeNG PRIVATE _UNICODE UNICODE)
