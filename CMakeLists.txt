cmake_minimum_required(VERSION 3.20)
project(LBTD_HRT_Shield_COMP_Patch VERSION 1.6.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: the patch runs inside Door Kickers 2 and must not require a separate VC++ runtime.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Door Kickers 2 is 64-bit; configure with an x64 toolchain")
endif()

add_library(${PROJECT_NAME} SHARED
    src/Plugin.cpp
    src/LBTDLocator.cpp
    src/Config.cpp
    src/ShieldXml.cpp
)

target_include_directories(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/dk2ml"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    PLUGIN_VERSION="${PROJECT_VERSION}"
)

set_target_properties(${PROJECT_NAME} PROPERTIES
    OUTPUT_NAME "LBTD_HRT_Shield_COMP_Patch"
)
