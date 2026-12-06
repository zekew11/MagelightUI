cmake_minimum_required(VERSION 3.25)

# D7 spike: host events to Papyrus through F4SE's external events (RegisterForExternalEvent).
# Throwaway; see src/main.cpp and docs/FO4_RESEARCH.md D7. data/ (MgSpikeD7.esp and the compiled scripts,
# make_esp.py and compile.ps1) is deployed beside F4SE/ by build-spike.ps1.
project(MgSpikeD7 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CommonLibF4 CONFIG REQUIRED)

add_library(MgSpikeD7 SHARED
    src/main.cpp
)

target_link_libraries(MgSpikeD7 PRIVATE CommonLibF4::CommonLibF4)
target_compile_options(MgSpikeD7 PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8 /EHsc)
target_compile_definitions(MgSpikeD7 PRIVATE _UNICODE UNICODE)
