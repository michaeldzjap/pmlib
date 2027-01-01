include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/catch2
    GIT_TAG        v3.16.1
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(Catch2)

add_executable(pmlib_tests
    test_resonators.cpp
    test_resamplers.cpp
    test_network.cpp
    test_sc_ugen.cpp
    "${PROJECT_SOURCE_DIR}/hosts/supercollider/PMLibUGens.cpp"
)

if(NOT MSVC)
    set_source_files_properties(
        "${PROJECT_SOURCE_DIR}/hosts/supercollider/PMLibUGens.cpp"
        PROPERTIES COMPILE_OPTIONS "-Wno-unused-parameter"
    )
endif()

target_include_directories(pmlib_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/mocks"
    "${PROJECT_SOURCE_DIR}/hosts/supercollider"
)

target_link_libraries(pmlib_tests PRIVATE
    pmlib::core
    Catch2::Catch2WithMain
)
pmlib_configure_target(pmlib_tests)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(pmlib_tests PRIVATE -Wno-c2y-extensions)
endif()

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(CTest)
include(Catch)
catch_discover_tests(pmlib_tests)
