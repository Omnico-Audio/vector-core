# APEP: layered distortion. VST3 + CLAP + Standalone.

juce_add_plugin(Apep
    COMPANY_NAME             "Omnico Audio"
    BUNDLE_ID                "com.omnicoaudio.apep"
    PLUGIN_MANUFACTURER_CODE Omni
    PLUGIN_CODE              Apep
    FORMATS                  VST3 Standalone
    PRODUCT_NAME             "APEP"
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        FALSE
    IS_MIDI_EFFECT           FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD  FALSE
    VST3_CATEGORIES          Fx Distortion)

clap_juce_extensions_plugin(TARGET Apep
    CLAP_ID       "com.omnicoaudio.apep"
    CLAP_FEATURES audio-effect distortion)

target_sources(Apep PRIVATE
    Source/ApepProcessor.cpp
    Source/ApepEditor.cpp
    ${PROJECT_SOURCE_DIR}/ui/Components.cpp
    ${PROJECT_SOURCE_DIR}/ui/Shell.cpp)

target_include_directories(Apep PRIVATE ${PROJECT_SOURCE_DIR}/ui)

target_compile_definitions(Apep PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Apep
    PRIVATE
        vector_core
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
