cmake_minimum_required(VERSION 3.22)

project(Effectiz VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Locate JUCE: explicit override -> local external/JUCE -> sibling lulz-chorus JUCE
if(DEFINED EFFECTIZ_JUCE_DIR AND EXISTS "${EFFECTIZ_JUCE_DIR}/CMakeLists.txt")
    set(JUCE_PATH "${EFFECTIZ_JUCE_DIR}")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE/CMakeLists.txt")
    set(JUCE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../lulz-chorus/external/JUCE/CMakeLists.txt")
    set(JUCE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../lulz-chorus/external/JUCE")
else()
    message(FATAL_ERROR "JUCE not found. Set -DEFFECTIZ_JUCE_DIR=<path to JUCE>.")
endif()

message(STATUS "Using JUCE from: ${JUCE_PATH}")
add_subdirectory("${JUCE_PATH}" "${CMAKE_CURRENT_BINARY_DIR}/external/JUCE")

juce_add_plugin(Effectiz
    COMPANY_NAME "Effectiz Audio"
    BUNDLE_ID "com.effectizaudio.effectiz"
    PLUGIN_MANUFACTURER_CODE Effz
    PLUGIN_CODE Efz1
    FORMATS VST3 Standalone
    PRODUCT_NAME "Effectiz"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
)

juce_generate_juce_header(Effectiz)

target_sources(Effectiz
    PRIVATE
        Source/model/FxTypes.h
        Source/model/PresetLibrary.h
        Source/model/TimelineAudioStore.h
        Source/dsp/DspUtils.h
        Source/dsp/ThrowEngine.h
        Source/dsp/ReverseEngine.h
        Source/dsp/StutterEngine.h
        Source/dsp/TapeEngine.h
        Source/dsp/DemonEngine.h
        Source/dsp/DoublerEngine.h
        Source/dsp/RiserEngine.h
        Source/dsp/AtmosRiserEngine.h
        Source/dsp/EffectizEngine.h
        Source/ui/EffectizLookAndFeel.h
        Source/ui/HeaderBar.h
        Source/ui/WaveformCanvas.h
        Source/ui/PresetsPanel.h
        Source/ui/FxDockComponent.h
        Source/ui/AtmosRiserView.h
        Source/PluginProcessor.h
        Source/PluginProcessor.cpp
        Source/PluginEditor.h
        Source/PluginEditor.cpp
)

target_include_directories(Effectiz
    PRIVATE
        Source
)

target_compile_definitions(Effectiz
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_WINDOWS_MEDIA_FORMAT=1
)

target_link_libraries(Effectiz
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Standalone DSP verification test executable
juce_add_console_app(EffectizDspTest
    PRODUCT_NAME "EffectizDspTest"
)

juce_generate_juce_header(EffectizDspTest)

target_sources(EffectizDspTest
    PRIVATE
        Tests/EffectizSelfTest.cpp
)

target_include_directories(EffectizDspTest
    PRIVATE
        Source
)

target_compile_definitions(EffectizDspTest
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_WINDOWS_MEDIA_FORMAT=1
)

target_link_libraries(EffectizDspTest
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_graphics
        juce::juce_core
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)
