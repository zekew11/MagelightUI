cmake_minimum_required(VERSION 3.25)

# OG spike: checks the seam's OG candidates on Old-Gen 1.10.163 (read only; docs in src/main.cpp).
project(MgSpikeOG VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CommonLibF4 CONFIG REQUIRED)

add_library(MgSpikeOG SHARED
    src/main.cpp
)

target_link_libraries(MgSpikeOG PRIVATE CommonLibF4::CommonLibF4)
target_compile_options(MgSpikeOG PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8 /EHsc)
target_compile_definitions(MgSpikeOG PRIVATE _UNICODE UNICODE)
