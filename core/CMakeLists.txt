cmake_minimum_required(VERSION 3.20)
project(pmlib_core LANGUAGES CXX)

if(NOT TARGET pmlib)
    add_library(pmlib STATIC
        pmlib.cpp
        pmlib.hpp
    )

    target_compile_features(pmlib PUBLIC cxx_std_23)
    set_target_properties(pmlib PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_include_directories(pmlib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

    option(NATIVE_SIMD "Enable -march=native / AVX2 for local machine builds" ON)

    if(MSVC)
        target_compile_options(pmlib PRIVATE /O2 /fp:contract)
        if(NATIVE_SIMD)
            target_compile_options(pmlib PRIVATE /arch:AVX2)
        endif()
    else()
        target_compile_options(pmlib PRIVATE
            -O3
            -fno-math-errno
            -fno-trapping-math
            -ffp-contract=fast
            -Wall
            -Wextra
        )
        if(NATIVE_SIMD)
            target_compile_options(pmlib PRIVATE -march=native)
        endif()
    endif()
endif()
