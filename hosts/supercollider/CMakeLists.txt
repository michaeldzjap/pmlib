set(SC_PATH "" CACHE PATH "Path to SuperCollider source directory")
option(SUPERNOVA "Build plugin for Supernova as well as scsynth" OFF)

if(NOT SC_PATH)
    message(FATAL_ERROR "Please set -DSC_PATH=/path/to/supercollider")
endif()

if(NOT EXISTS "${SC_PATH}/include/plugin_interface/SC_PlugIn.hpp")
    message(FATAL_ERROR "SC_PlugIn.hpp not found under ${SC_PATH}/include/plugin_interface")
endif()

function(add_sc_plugin target_name)
    add_library(${target_name} MODULE
        PMLibUGens.hpp
        PMLibUGens.cpp
    )

    target_compile_features(${target_name} PRIVATE cxx_std_23)

    target_include_directories(${target_name} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${SC_PATH}/include/plugin_interface"
        "${SC_PATH}/include/common"
        "${SC_PATH}/common"
    )

    target_link_libraries(${target_name} PRIVATE pmlib::core)

    set_target_properties(${target_name} PROPERTIES PREFIX "")
    if(APPLE)
        set_target_properties(${target_name} PROPERTIES SUFFIX ".scx")
    elseif(WIN32)
        set_target_properties(${target_name} PROPERTIES SUFFIX ".dll")
    else()
        set_target_properties(${target_name} PROPERTIES SUFFIX ".so")
    endif()

    if(MSVC)
        target_compile_options(${target_name} PRIVATE /O2)
    else()
        target_compile_options(${target_name} PRIVATE -O3)
    endif()
endfunction()

add_sc_plugin(PMLibUGens)

if(SUPERNOVA)
    add_sc_plugin(PMLibUGens_supernova)
    target_compile_definitions(PMLibUGens_supernova PRIVATE NOVA_SIMD)
    target_include_directories(PMLibUGens_supernova PRIVATE
        "${SC_PATH}/external_libraries/nova-simd"
    )
endif()

# Install binary + sc/PMLibUGens.sc into SuperCollider's Extensions folder
set(INSTALL_DIR "${CMAKE_INSTALL_PREFIX}/PMLibUGens" CACHE PATH "Extension install directory")
install(TARGETS PMLibUGens DESTINATION "${INSTALL_DIR}")
if(SUPERNOVA)
    install(TARGETS PMLibUGens_supernova DESTINATION "${INSTALL_DIR}")
endif()
install(FILES
    sc/PMLibUGens.sc
    sc/TestPMNetwork.sc
    DESTINATION "${INSTALL_DIR}/Classes"
)
install(DIRECTORY sc/HelpSource DESTINATION "${INSTALL_DIR}")
