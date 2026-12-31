# PLEIADIC: XY glitch processor. VST3 + CLAP + Standalone.

juce_add_plugin(Pleiadic
    COMPANY_NAME             "Omnico Audio"
    BUNDLE_ID                "com.omnicoaudio.pleiadic"
    PLUGIN_MANUFACTURER_CODE Omni
    PLUGIN_CODE              Plei
    FORMATS                  VST3 Standalone
    PRODUCT_NAME             "PLEIADIC"
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        FALSE
    IS_MIDI_EFFECT           FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD  FALSE
    VST3_CATEGORIES          Fx Delay)

clap_juce_extensions_plugin(TARGET Pleiadic
    CLAP_ID       "com.omnicoaudio.pleiadic"
    CLAP_FEATURES audio-effect glitch delay)

target_sources(Pleiadic PRIVATE
    Source/PleiadicProcessor.cpp
    Source/PleiadicEditor.cpp
    ${PROJECT_SOURCE_DIR}/ui/Components.cpp
    ${PROJECT_SOURCE_DIR}/ui/Shell.cpp)

target_include_directories(Pleiadic PRIVATE ${PROJECT_SOURCE_DIR}/ui)

target_compile_definitions(Pleiadic PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Pleiadic
    PRIVATE
        vector_core
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
