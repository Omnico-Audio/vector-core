cmake_minimum_required(VERSION 3.22)
project(VectorCore VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(VC_BUILD_TESTS  "Build the Vector Core unit tests and render tool" ON)
option(VC_BUILD_PLUGIN "Build the JUCE plugins (needs libs/ or downloads JUCE and clap-juce-extensions)" ON)
option(VC_BUILD_UI_CHECK "Build <plugin>_ui_check: opens each editor, checks it and saves pictures (needs a display)" OFF)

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

    add_executable(orrery_tests tests/test_orrery.cpp)
    target_link_libraries(orrery_tests PRIVATE vector_core)
    add_test(NAME orrery_tests COMMAND orrery_tests)

    add_executable(orrery_render tools/orrery_render.cpp)
    target_link_libraries(orrery_render PRIVATE vector_core)

    add_executable(apep_tests tests/test_apep.cpp)
    target_link_libraries(apep_tests PRIVATE vector_core)
    add_test(NAME apep_tests COMMAND apep_tests)

    add_executable(apep_render tools/apep_render.cpp)
    target_link_libraries(apep_render PRIVATE vector_core)

    add_executable(pleiadic_tests tests/test_pleiadic.cpp)
    target_link_libraries(pleiadic_tests PRIVATE vector_core)
    add_test(NAME pleiadic_tests COMMAND pleiadic_tests)

    add_executable(pleiadic_render tools/pleiadic_render.cpp)
    target_link_libraries(pleiadic_render PRIVATE vector_core)
endif()

# ---- Plugins (VST3 + CLAP + Standalone each) -------------------------------------
if(VC_BUILD_PLUGIN)
    include(cmake/Libs.cmake)
    add_subdirectory(plugins/vectortest)
    add_subdirectory(plugins/orrery)
    add_subdirectory(plugins/apep)
    add_subdirectory(plugins/pleiadic)
    if(VC_BUILD_UI_CHECK)
        foreach(p Apep Orrery Pleiadic)
            string(TOLOWER ${p} lower)
            target_compile_definitions(${p} PUBLIC JUCE_MODAL_LOOPS_PERMITTED=1)   # the check runs the timers itself
            add_executable(${lower}_ui_check tools/ui_check.cpp)
            target_include_directories(${lower}_ui_check PRIVATE ui $<TARGET_PROPERTY:${p},INCLUDE_DIRECTORIES>)
            target_compile_definitions(${lower}_ui_check PRIVATE $<TARGET_PROPERTY:${p},COMPILE_DEFINITIONS>)
            target_link_libraries(${lower}_ui_check PRIVATE ${p} vector_core)
        endforeach()
    endif()
endif()
