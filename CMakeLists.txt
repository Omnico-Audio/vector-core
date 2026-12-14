cmake_minimum_required(VERSION 3.22)
project(VectorCore VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(VC_BUILD_TESTS  "Build the Vector Core unit tests and render tool" ON)
option(VC_BUILD_PLUGIN "Build the JUCE test plugin (downloads JUCE and clap-juce-extensions)" ON)

# ---- Vector Core: framework-free library --------------------------------------
add_library(vector_core STATIC core/src/VectorCore.cpp)
target_include_directories(vector_core PUBLIC core/include dsp/include)
if(MSVC)
    target_compile_options(vector_core PRIVATE /W4)
else()
    target_compile_options(vector_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
set_target_properties(vector_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---- Tests and offline render tool ---------------------------------------------
if(VC_BUILD_TESTS)
    enable_testing()
    add_executable(vector_core_tests tests/test_main.cpp)
    target_link_libraries(vector_core_tests PRIVATE vector_core)
    add_test(NAME vector_core_tests COMMAND vector_core_tests)

    add_executable(vector_render tools/render.cpp)
    target_link_libraries(vector_render PRIVATE vector_core)
endif()

# ---- JUCE test plugin (VST3 + CLAP + Standalone) --------------------------------
if(VC_BUILD_PLUGIN)
    add_subdirectory(plugin)
endif()
