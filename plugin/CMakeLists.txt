# Vector Core test plugin: VST3 + CLAP + Standalone.
# JUCE and clap-juce-extensions are downloaded at configure time.

# Libraries are pinned to exact commits: JUCE 8.0.6, and the clap-juce-extensions
# commit that supports it on Linux. scripts/fetch-libs.sh puts them in libs/;
# if libs/ is missing, CMake downloads the same commits itself.
set(VC_JUCE_COMMIT "51a8a6d7aeae7326956d747737ccf1575e61e209")
set(VC_CLAP_JUCE_COMMIT "6da5b6dc5b3c342c99409410c2251c3f95a0b761")

if(EXISTS "${PROJECT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
    add_subdirectory("${PROJECT_SOURCE_DIR}/libs/JUCE" "${CMAKE_BINARY_DIR}/libs/JUCE")
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${VC_JUCE_COMMIT})
    FetchContent_MakeAvailable(JUCE)
endif()

if(EXISTS "${PROJECT_SOURCE_DIR}/libs/clap-juce-extensions/CMakeLists.txt")
    add_subdirectory("${PROJECT_SOURCE_DIR}/libs/clap-juce-extensions" "${CMAKE_BINARY_DIR}/libs/clap-juce-extensions")
else()
    include(FetchContent)
    FetchContent_Declare(clap_juce_extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG        ${VC_CLAP_JUCE_COMMIT}
        GIT_SUBMODULES_RECURSE ON)
    FetchContent_MakeAvailable(clap_juce_extensions)
endif()

juce_add_plugin(VectorCoreTest
    COMPANY_NAME             "Vector Core Dev"
    BUNDLE_ID                "dev.vectorcore.test"
    PLUGIN_MANUFACTURER_CODE Vcdv
    PLUGIN_CODE              Vct1
    FORMATS                  VST3 Standalone
    PRODUCT_NAME             "VectorCoreTest"
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        FALSE
    IS_MIDI_EFFECT           FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD  FALSE
    VST3_CATEGORIES          Fx Filter Delay)

clap_juce_extensions_plugin(TARGET VectorCoreTest
    CLAP_ID       "dev.vectorcore.test"
    CLAP_FEATURES audio-effect filter delay)

target_sources(VectorCoreTest PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Components.cpp)

target_compile_definitions(VectorCoreTest PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(VectorCoreTest
    PRIVATE
        vector_core
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
