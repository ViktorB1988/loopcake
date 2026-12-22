cmake_minimum_required(VERSION 3.22)
project(SongEditTest CXX)
set(CMAKE_CXX_STANDARD 17)
# The engine must build without JUCE: if it ever includes a JUCE header again, this target stops compiling.
add_executable(SongEditTest SongEditTest.cpp
    ../engine/SynthEngine.cpp ../engine/PianoEngine.cpp ../engine/DrumEngine.cpp ../engine/ToneEngine.cpp ../engine/Effects.cpp ../engine/Core.cpp ../engine/SongSnapshot.cpp)
target_include_directories(SongEditTest PRIVATE ../engine)

# Native side of the wasm render comparison (web/test_wasm_render.mjs).
add_executable(CoreRender CoreRender.cpp
    ../engine/SynthEngine.cpp ../engine/PianoEngine.cpp ../engine/DrumEngine.cpp ../engine/ToneEngine.cpp ../engine/Effects.cpp ../engine/Core.cpp ../engine/SongSnapshot.cpp)
target_include_directories(CoreRender PRIVATE ../engine)
