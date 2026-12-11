cmake_minimum_required(VERSION 3.25)

project(PaganVST3 VERSION 0.1.0 LANGUAGES C CXX)

include(CTest)
include(FetchContent)

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

if(WIN32)
    find_package(FluidSynth CONFIG REQUIRED)
    set(PAGAN_FLUIDSYNTH_TARGET FluidSynth::libfluidsynth)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FluidSynth REQUIRED IMPORTED_TARGET fluidsynth)
    set(PAGAN_FLUIDSYNTH_TARGET PkgConfig::FluidSynth)
endif()

juce_add_plugin(PaganVST3
    COMPANY_NAME "Dexter U.S."
    BUNDLE_ID "org.pytheory.pagan-vst3"
    PLUGIN_MANUFACTURER_CODE QfSm
    PLUGIN_CODE PgSf
    PRODUCT_NAME "Heretic"
    DESCRIPTION "A MIDI instrument with optional sequencer MIDI output"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3
    VST3_CATEGORIES Instrument Sampler
)

target_sources(PaganVST3
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/ScalaTuning.cpp
        Source/ScalaTuning.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/SequencerGridComponent.cpp
        Source/SequencerGridComponent.h
        Source/ArrangementTimelineComponent.cpp
        Source/ArrangementTimelineComponent.h
)

target_compile_features(PaganVST3 PRIVATE cxx_std_17)

target_compile_definitions(PaganVST3
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(PaganVST3
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        ${PAGAN_FLUIDSYNTH_TARGET}
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

if(BUILD_TESTING)
    add_executable(HereticWavSampleTests tests/WavSamplePlaybackTests.cpp)
    target_compile_features(HereticWavSampleTests PRIVATE cxx_std_17)
    target_compile_definitions(HereticWavSampleTests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
    )
    target_link_libraries(HereticWavSampleTests PRIVATE
        PaganVST3
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        ${PAGAN_FLUIDSYNTH_TARGET}
    )
    add_test(NAME heretic_wav_and_midi_output COMMAND HereticWavSampleTests)
endif()
