# ORRERY: rhythmic modulation processor. VST3 + CLAP + Standalone.

juce_add_plugin(Orrery
    COMPANY_NAME             "Omnico Audio"
    BUNDLE_ID                "com.omnicoaudio.orrery"
    PLUGIN_MANUFACTURER_CODE Omni
    PLUGIN_CODE              Orry
    FORMATS                  VST3 Standalone
    PRODUCT_NAME             "ORRERY"
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        FALSE
    IS_MIDI_EFFECT           FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD  FALSE
    VST3_CATEGORIES          Fx Modulation Delay)

clap_juce_extensions_plugin(TARGET Orrery
    CLAP_ID       "com.omnicoaudio.orrery"
    CLAP_FEATURES audio-effect chorus phaser flanger delay)

target_sources(Orrery PRIVATE
    Source/OrreryProcessor.cpp
    Source/OrreryEditor.cpp
    ${PROJECT_SOURCE_DIR}/ui/Components.cpp
    ${PROJECT_SOURCE_DIR}/ui/Shell.cpp)

target_include_directories(Orrery PRIVATE ${PROJECT_SOURCE_DIR}/ui)

target_compile_definitions(Orrery PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Orrery
    PRIVATE
        vector_core
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
