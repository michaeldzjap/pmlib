cmake_minimum_required(VERSION 3.25)
project(pmlib VERSION 1.0.0 LANGUAGES CXX)
project(pmlib LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(PMLIB_BUILD_SUPERCOLLIDER "Build SuperCollider UGen host" OFF)
option(PMLIB_BUILD_PD "Build Pure Data external host" OFF)
option(PMLIB_BUILD_TESTS "Build unit tests" ${PROJECT_IS_TOP_LEVEL})
option(PMLIB_NATIVE_ARCH "Enable -march=native / AVX2 for SIMD vectorization" ON)
option(PMLIB_ENABLE_CLANG_TIDY "Run clang-tidy during build" OFF)
option(PMLIB_ENABLE_CLANG_FORMAT "Enable clang-format targets" ${PROJECT_IS_TOP_LEVEL})

# --- Developer Tooling ---
set(_PMLIB_LLVM_HINTS
    /opt/homebrew/opt/llvm/bin
    /usr/local/opt/llvm/bin
)

if(PMLIB_ENABLE_CLANG_TIDY)
    find_program(CLANG_TIDY_EXE NAMES clang-tidy HINTS ${_PMLIB_LLVM_HINTS})
    if(CLANG_TIDY_EXE)
        if(APPLE)
            cmake_path(GET CLANG_TIDY_EXE PARENT_PATH _LLVM_BIN_DIR)
            cmake_path(GET _LLVM_BIN_DIR PARENT_PATH _LLVM_ROOT_DIR)
            set(PMLIB_CLANG_TIDY_CMD
                "${CLANG_TIDY_EXE};--extra-arg-before=-isystem${_LLVM_ROOT_DIR}/include/c++/v1"
            )
        else()
            set(PMLIB_CLANG_TIDY_CMD "${CLANG_TIDY_EXE}")
        endif()
    else()
        message(WARNING "PMLIB_ENABLE_CLANG_TIDY is ON, but clang-tidy was not found.")
    endif()
endif()

if(PMLIB_ENABLE_CLANG_FORMAT)
    find_program(CLANG_FORMAT_EXE NAMES clang-format HINTS ${_PMLIB_LLVM_HINTS})
    if(CLANG_FORMAT_EXE)
        file(GLOB_RECURSE PMLIB_FORMAT_FILES CONFIGURE_DEPENDS
            "${PROJECT_SOURCE_DIR}/core/*.[ch]pp"
            "${PROJECT_SOURCE_DIR}/hosts/*.[ch]pp"
            "${PROJECT_SOURCE_DIR}/tests/*.[ch]pp"
        )

        add_custom_target(format
            COMMAND "${CLANG_FORMAT_EXE}" -i ${PMLIB_FORMAT_FILES}
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            COMMENT "Formatting C++ files with clang-format"
            VERBATIM
        )

        add_custom_target(format-check
            COMMAND "${CLANG_FORMAT_EXE}" --dry-run --Werror ${PMLIB_FORMAT_FILES}
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            COMMENT "Checking C++ formatting with clang-format"
            VERBATIM
        )
    else()
        message(WARNING "PMLIB_ENABLE_CLANG_FORMAT is ON, but clang-format was not found.")
    endif()
endif()

# --- Shared Compiler Options & Target Helper ---
add_library(pmlib_common_options INTERFACE)
target_compile_features(pmlib_common_options INTERFACE cxx_std_23)

if(MSVC)
    target_compile_options(pmlib_common_options INTERFACE
        $<$<CONFIG:Release>:/O2>
        /W4 /EHsc /fp:precise
    )
    if(PMLIB_NATIVE_ARCH)
        target_compile_options(pmlib_common_options INTERFACE /arch:AVX2)
    endif()
else()
    target_compile_options(pmlib_common_options INTERFACE
        $<$<CONFIG:Release>:-O3>
        -Wall -Wextra -Wpedantic
        -fno-math-errno -fno-trapping-math
    )
    if(PMLIB_NATIVE_ARCH)
        target_compile_options(pmlib_common_options INTERFACE -march=native)
    endif()
endif()

function(pmlib_configure_target target_name)
    target_link_libraries(${target_name} PRIVATE pmlib_common_options)
    set_target_properties(${target_name} PROPERTIES
        COMPILE_WARNING_AS_ERROR ON
    )
    if(PMLIB_CLANG_TIDY_CMD)
        set_target_properties(${target_name} PROPERTIES
            CXX_CLANG_TIDY "${PMLIB_CLANG_TIDY_CMD}"
        )
    endif()
endfunction()

# --- Core Library ---
add_library(pmlib STATIC
    core/pmlib.cpp
    core/pmlib.hpp
)
add_library(pmlib::core ALIAS pmlib)

target_include_directories(pmlib PUBLIC
    "${PROJECT_SOURCE_DIR}/core"
)
set_target_properties(pmlib PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)
pmlib_configure_target(pmlib)

# --- Subdirectories ---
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
