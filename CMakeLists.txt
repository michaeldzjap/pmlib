cmake_minimum_required(VERSION 3.21)
project(pmlib LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(PMLIB_BUILD_SUPERCOLLIDER "Build SuperCollider UGen host" OFF)
option(PMLIB_BUILD_PD "Build Pure Data external host" OFF)
option(PMLIB_BUILD_TESTS "Build unit tests" ON)
option(PMLIB_NATIVE_ARCH "Enable -march=native / AVX2 for SIMD vectorization" ON)

add_library(pmlib STATIC
    core/pmlib.cpp
    core/pmlib.hpp
)
add_library(pmlib::core ALIAS pmlib)

target_include_directories(pmlib PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/core"
)
set_target_properties(pmlib PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    COMPILE_WARNING_AS_ERROR ON
)

if(MSVC)
    target_compile_options(pmlib PRIVATE $<$<CONFIG:Release>:/O2> /W4 /EHsc /fp:precise)
    if(PMLIB_NATIVE_ARCH)
        target_compile_options(pmlib PRIVATE /arch:AVX2)
    endif()
else()
    target_compile_options(pmlib PRIVATE $<$<CONFIG:Release>:-O3> -Wall -Wextra -Wpedantic -fno-math-errno -fno-trapping-math)
    if(PMLIB_NATIVE_ARCH)
        target_compile_options(pmlib PRIVATE -march=native)
    endif()
endif()


if(PMLIB_BUILD_SUPERCOLLIDER)
    add_subdirectory(hosts/supercollider)
endif()

if(PMLIB_BUILD_PD)
    add_subdirectory(hosts/pd)
endif()

if(PMLIB_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
