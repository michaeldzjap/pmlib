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
option(PMLIB_ENABLE_CLANG_TIDY "Run clang-tidy during build" OFF)

if(PMLIB_ENABLE_CLANG_TIDY)
    find_program(
        CLANG_TIDY_EXE
        NAMES clang-tidy
        HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin
    )

    if(CLANG_TIDY_EXE)
        if(APPLE)
            get_filename_component(LLVM_BIN_DIR "${CLANG_TIDY_EXE}" DIRECTORY)
            get_filename_component(LLVM_ROOT_DIR "${LLVM_BIN_DIR}" DIRECTORY)
            set(PMLIB_CLANG_TIDY_CMD
                "${CLANG_TIDY_EXE};--extra-arg-before=-isystem${LLVM_ROOT_DIR}/include/c++/v1"
            )
        else()
            set(PMLIB_CLANG_TIDY_CMD "${CLANG_TIDY_EXE}")
        endif()
    else()
        message(WARNING "PMLIB_ENABLE_CLANG_TIDY is ON, but clang-tidy was not found.")
    endif()
endif()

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

if(PMLIB_CLANG_TIDY_CMD)
    set_target_properties(pmlib PROPERTIES CXX_CLANG_TIDY "${PMLIB_CLANG_TIDY_CMD}")
endif()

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

find_program(
    CLANG_FORMAT_EXE
    NAMES clang-format
    HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin
)

if(CLANG_FORMAT_EXE)
    file(GLOB_RECURSE PMLIB_FORMAT_FILES CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/core/*.hpp"
        "${CMAKE_SOURCE_DIR}/core/*.cpp"
        "${CMAKE_SOURCE_DIR}/hosts/*.hpp"
        "${CMAKE_SOURCE_DIR}/hosts/*.cpp"
        "${CMAKE_SOURCE_DIR}/tests/*.hpp"
        "${CMAKE_SOURCE_DIR}/tests/*.cpp"
    )

    add_custom_target(format
        COMMAND "${CLANG_FORMAT_EXE}" -i ${PMLIB_FORMAT_FILES}
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Formatting C++ files with clang-format"
        VERBATIM
    )

    add_custom_target(format-check
        COMMAND "${CLANG_FORMAT_EXE}" --dry-run --Werror ${PMLIB_FORMAT_FILES}
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Checking C++ formatting with clang-format"
        VERBATIM
    )
endif()
