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
    ../hosts/supercollider/PMLibUGens.cpp
)

if(PMLIB_CLANG_TIDY_CMD)
    set_target_properties(pmlib_tests PROPERTIES CXX_CLANG_TIDY "${PMLIB_CLANG_TIDY_CMD}")
endif()

target_include_directories(pmlib_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/mocks"
    "${CMAKE_SOURCE_DIR}/hosts/supercollider"
)

target_compile_features(pmlib_tests PRIVATE cxx_std_23)

target_link_libraries(pmlib_tests PRIVATE
    pmlib::core
    Catch2::Catch2WithMain
)

set_target_properties(pmlib_tests PROPERTIES
    COMPILE_WARNING_AS_ERROR ON
)

if(MSVC)
    target_compile_options(pmlib_tests PRIVATE /W4 /EHsc)
else()
    target_compile_options(pmlib_tests PRIVATE -Wall -Wextra -Wpedantic)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(pmlib_tests PRIVATE -Wno-c2y-extensions)
    endif()
endif()

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(CTest)
include(Catch)
catch_discover_tests(pmlib_tests)
