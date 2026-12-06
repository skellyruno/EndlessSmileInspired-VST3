cmake_minimum_required(VERSION 3.22)
project(EndlessSmileInspired VERSION 1.4.0)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(EndlessSmileInspired
    COMPANY_NAME "Skelly Audio"
    BUNDLE_ID "audio.skelly.endlesssmileinspired"
    PLUGIN_MANUFACTURER_CODE Skly
    PLUGIN_CODE EsI1
    FORMATS VST3
    PRODUCT_NAME "Skell Smile"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)
juce_add_binary_data(EndlessSmileAssets SOURCES Assets/dial_well.png Assets/knob_cap_big.png)
target_sources(EndlessSmileInspired PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# Generate JuceHeader.h for source files that include <JuceHeader.h>.
juce_generate_juce_header(EndlessSmileInspired)
target_compile_features(EndlessSmileInspired PRIVATE cxx_std_17)
target_compile_definitions(EndlessSmileInspired PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(EndlessSmileInspired PRIVATE
    EndlessSmileAssets juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# Opt-in native-editor capture: links the same shared plugin implementation.
# Not a shipping format and not a replacement for physical DAW validation.
option(SKELL_SMILE_UI_CAPTURE "Build the native Skell Smile QA capture adapter" OFF)
if(SKELL_SMILE_UI_CAPTURE)
    juce_add_console_app(SkellSmileCapture PRODUCT_NAME "Skell Smile QA Capture")
    # The plugin's PUBLIC JUCE_STANDALONE_APPLICATION definition is authoritative
    # for this adapter; remove the conflicting console-app default, not warnings.
    get_target_property(_capture_defs SkellSmileCapture COMPILE_DEFINITIONS)
    list(REMOVE_ITEM _capture_defs "JUCE_STANDALONE_APPLICATION=1")
    set_property(TARGET SkellSmileCapture PROPERTY COMPILE_DEFINITIONS "${_capture_defs}")
    target_sources(SkellSmileCapture PRIVATE tests/ui_capture.cpp)
    target_include_directories(SkellSmileCapture PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/EndlessSmileInspired_artefacts/JuceLibraryCode")
    target_compile_features(SkellSmileCapture PRIVATE cxx_std_17)
    target_link_libraries(SkellSmileCapture PRIVATE EndlessSmileInspired EndlessSmileAssets
        juce::juce_audio_utils juce::juce_dsp
        juce::juce_recommended_config_flags)
endif()
