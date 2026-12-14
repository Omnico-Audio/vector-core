# Vector Core test plugin: VST3 + CLAP + Standalone.

juce_add_plugin(VectorCoreTest
    COMPANY_NAME             "Omnico Audio"
    BUNDLE_ID                "com.omnicoaudio.vectorcoretest"
    PLUGIN_MANUFACTURER_CODE Omni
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
    CLAP_ID       "com.omnicoaudio.vectorcoretest"
    CLAP_FEATURES audio-effect filter delay)

target_sources(VectorCoreTest PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    ${PROJECT_SOURCE_DIR}/ui/Components.cpp)

target_include_directories(VectorCoreTest PRIVATE ${PROJECT_SOURCE_DIR}/ui)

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
