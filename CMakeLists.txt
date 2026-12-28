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

# Windows: JUCE opens every window (menus, popups, dialogs) with Direct2D, which makes popup menus
# open noticeably late. Use the software renderer (engine 0) instead. Idempotent patch of the fetched source.
if(WIN32)
    set(_juce_win "${juce_SOURCE_DIR}/modules/juce_gui_basics/native/juce_Windowing_windows.cpp")
    file(READ "${_juce_win}" _juce_win_text)
    string(REPLACE "(HWND) parentHWND, false, 1 };" "(HWND) parentHWND, false, 0 };" _juce_win_patched "${_juce_win_text}")
    if(NOT _juce_win_patched STREQUAL _juce_win_text)
        file(WRITE "${_juce_win}" "${_juce_win_patched}")
        message(STATUS "Patched JUCE: software renderer for all windows")
    endif()
endif()

juce_add_gui_app(CustomDAW
    PRODUCT_NAME "Loopcake"
    COMPANY_NAME "Personal"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon_small.png")

if(WIN32)
    target_link_libraries(CustomDAW PRIVATE dwmapi crypt32)
endif()

target_sources(CustomDAW PRIVATE
    Source/Main.cpp
    Source/MainComponent.cpp
    Source/MainComponent.h
    Source/MainCommon.h
    Source/MainClips.cpp
    Source/MainMelodies.cpp
    Source/MainBeat.cpp
    Source/MainFloat.cpp
    Source/BeatMaker.h
    Source/BeatBuilderPanel.h
    Source/DemoSong.h
    Source/MainCloud.cpp
    Source/Cloud.cpp
    Source/Cloud.h
    Source/MainMarkers.cpp
    Source/MainEffects.cpp
    Source/MainExport.cpp
    Source/MainHistory.cpp
    Source/MainMenu.cpp
    Source/MainMidi.cpp
    Source/MainLaunchkey.cpp
    Source/MainProject.cpp
    Source/MainRecording.cpp
    Source/MainTracks.cpp
    engine/SongEdit.h
    engine/SynthEngine.cpp
    engine/SynthEngine.h
    engine/Song.h
    engine/MidiEvent.h
    engine/Rng.h
    engine/Arpeggiator.h
    engine/Scheduler.h
    engine/Metronome.h
    engine/Mix.h
    engine/Music.h
    Source/Effects.cpp
    Source/Effects.h
    engine/Core.cpp
    engine/Core.h
    engine/SpinLock.h
    engine/Effects.cpp
    engine/Effects.h
    engine/Adsr.h
    engine/Audio.h
    engine/DelayTimes.h
    engine/Smoothed.h
    engine/SynthParams.h
    engine/TptFilter.h
    engine/VoicePool.h
    engine/ToneEngine.cpp
    engine/ToneEngine.h
    Source/MixerPanel.cpp
    Source/MixerPanel.h
    Source/MidiLearn.cpp
    Source/MidiLearn.h
    Source/LoadingSpinner.cpp
    Source/LoadingSpinner.h
    Source/SoundPanel.h
    Source/Favourites.h
    Source/PluginHost.cpp
    Source/PluginSafety.cpp
    Source/PluginHost.h
    Source/EffectInfo.h
    Source/EffectsPanel.cpp
    Source/EffectsPanel.h
    Source/InstrumentPicker.cpp
    Source/InstrumentPicker.h
    engine/PianoEngine.cpp
    engine/PianoEngine.h
    engine/DrumKit.h
    engine/DrumEngine.cpp
    engine/DrumEngine.h
    Source/ProjectFile.cpp
    Source/ProjectFile.h
    Source/PianoRollComponent.cpp
    Source/StepSequencer.cpp
    Source/StepSequencer.h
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

# Offline render of the Sequencer for before/after comparisons when the engine is refactored (not part of the app).
juce_add_console_app(GoldenRender PRODUCT_NAME "GoldenRender")
target_sources(GoldenRender PRIVATE
    tests/GoldenRender.cpp
    Source/Sequencer.cpp
    engine/SynthEngine.cpp
    engine/PianoEngine.cpp
    engine/DrumEngine.cpp
    engine/ToneEngine.cpp
    engine/Effects.cpp
    engine/Core.cpp
    Source/Effects.cpp)
target_include_directories(GoldenRender PRIVATE Source)
target_compile_definitions(GoldenRender PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1)
target_link_libraries(GoldenRender PRIVATE
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_recommended_config_flags)

# The Windows cloud client against a running service (see tests/CloudClientTest.cpp).
juce_add_console_app(CloudClientTest PRODUCT_NAME "CloudClientTest")
target_sources(CloudClientTest PRIVATE
    tests/CloudClientTest.cpp
    Source/Cloud.cpp)
target_compile_definitions(CloudClientTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(CloudClientTest PRIVATE juce::juce_core)
if(WIN32)
    target_link_libraries(CloudClientTest PRIVATE crypt32)
endif()

# Desktop reference for the web port: writes the test project and the engine snapshot of a project (see tests/SnapshotDump.cpp).
juce_add_console_app(SnapshotDump PRODUCT_NAME "SnapshotDump")
target_sources(SnapshotDump PRIVATE
    tests/SnapshotDump.cpp
    Source/ProjectFile.cpp
    engine/SongSnapshot.cpp
    engine/ToneEngine.cpp)
target_include_directories(SnapshotDump PRIVATE Source)
target_compile_definitions(SnapshotDump PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(SnapshotDump PRIVATE
    juce::juce_core
    juce::juce_recommended_config_flags)
