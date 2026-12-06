set(PENOMBRE_FORMATS Standalone VST3 LV2)
if(APPLE)
    list(APPEND PENOMBRE_FORMATS AU)
endif()

juce_add_plugin(Penombre
    COMPANY_NAME "Penombre"
    COMPANY_WEBSITE "https://penombre.local"
    BUNDLE_ID com.penombre.synth
    PLUGIN_MANUFACTURER_CODE Pnmb
    PLUGIN_CODE Pnb1
    FORMATS ${PENOMBRE_FORMATS}
    PRODUCT_NAME "Penombre"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    LV2URI "https://penombre.local/plugins/penombre"
    VST3_CATEGORIES Instrument Synth Generator
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    MICROPHONE_PERMISSION_ENABLED FALSE)

target_sources(Penombre PRIVATE
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/Widgets.cpp
    src/Theme.cpp)

target_compile_definitions(Penombre PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

target_link_libraries(Penombre
    PRIVATE
        penombre_core
        juce::juce_audio_utils
        juce::juce_audio_plugin_client
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
