cmake_minimum_required(VERSION 3.20)
project(ModalNetworkUGens LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(SC_PATH "" CACHE PATH "Path to SuperCollider source directory")
if(NOT SC_PATH)
    message(FATAL_ERROR "Please set -DSC_PATH=/path/to/supercollider")
endif()

option(BUILD_SUPERNOVA "Build Supernova version of the UGen" OFF)

# Pull in pmlib/core if not already added by a parent CMakeLists.txt
if(NOT TARGET pmlib_sc)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../core ${CMAKE_CURRENT_BINARY_DIR}/pmlib_core)
endif()

add_library(ModalNetwork MODULE ModalNetwork.cpp)
target_link_libraries(ModalNetwork PRIVATE pmlib_sc)

target_include_directories(ModalNetwork PRIVATE
    ${SC_PATH}/include/plugin_interface
    ${SC_PATH}/include/common
    ${SC_PATH}/common
)

set_target_properties(ModalNetwork PROPERTIES
    PREFIX ""
    CXX_VISIBILITY_PRESET hidden
)

if(APPLE OR WIN32)
    set_target_properties(ModalNetwork PROPERTIES SUFFIX ".scx")
else()
    set_target_properties(ModalNetwork PROPERTIES SUFFIX ".so")
endif()

if(BUILD_SUPERNOVA)
    add_library(ModalNetwork_supernova MODULE ModalNetwork.cpp)
    target_compile_definitions(ModalNetwork_supernova PRIVATE SUPERNOVA)
    target_link_libraries(ModalNetwork_supernova PRIVATE pmlib_sc)
    target_include_directories(ModalNetwork_supernova PRIVATE
        ${SC_PATH}/include/plugin_interface
        ${SC_PATH}/include/common
        ${SC_PATH}/common
    )
    set_target_properties(ModalNetwork_supernova PROPERTIES
        PREFIX ""
        CXX_VISIBILITY_PRESET hidden
    )
    if(APPLE OR WIN32)
        set_target_properties(ModalNetwork_supernova PROPERTIES SUFFIX ".scx")
    else()
        set_target_properties(ModalNetwork_supernova PROPERTIES SUFFIX ".so")
    endif()
endif()
