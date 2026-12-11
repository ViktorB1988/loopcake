cmake_minimum_required(VERSION 3.22)
project(CustomDAW VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.12
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_gui_app(CustomDAW
    PRODUCT_NAME "Loopcake"
    COMPANY_NAME "Personal"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png")

if(WIN32)
    target_link_libraries(CustomDAW PRIVATE dwmapi)
endif()

target_sources(CustomDAW PRIVATE
    Source/Main.cpp
    Source/MainComponent.cpp
    Source/MainComponent.h
    Source/SynthEngine.cpp
    Source/SynthEngine.h
    Source/Song.h
    Source/Effects.cpp
    Source/Effects.h
    Source/ToneEngine.cpp
    Source/ToneEngine.h
    Source/MixerPanel.cpp
    Source/MixerPanel.h
    Source/MidiLearn.cpp
    Source/MidiLearn.h
    Source/PluginHost.cpp
    Source/PluginHost.h
    Source/EffectInfo.h
    Source/EffectsPanel.cpp
    Source/EffectsPanel.h
    Source/InstrumentPicker.cpp
    Source/InstrumentPicker.h
    Source/PianoEngine.cpp
    Source/PianoEngine.h
    Source/DrumKit.h
    Source/DrumEngine.cpp
    Source/DrumEngine.h
    Source/ProjectFile.cpp
    Source/ProjectFile.h
    Source/PianoRollComponent.cpp
    Source/PianoRollComponent.h
    Source/Sequencer.cpp
    Source/Sequencer.h
    Source/TimelineComponent.cpp
    Source/TimelineComponent.h)

target_compile_definitions(CustomDAW PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_ASIO=1
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:CustomDAW,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="${CMAKE_PROJECT_VERSION}")

target_link_libraries(CustomDAW PRIVATE
    juce::juce_gui_extra
    juce::juce_audio_utils
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
