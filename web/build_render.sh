#!/bin/sh
# Builds tests/wasm/CoreRenderWasm.cpp (engine::Core render scenarios) to web/spike/render.wasm. EMSDK = your emsdk folder.
EMSDK=${EMSDK:-/d/Git-Projects/emsdk}
export EM_CONFIG="$EMSDK/.emscripten"
export EMSDK_NODE="$EMSDK/node/24.19.0_64bit/node.exe"
"$EMSDK/python/3.13.3_64bit/python.exe" "$EMSDK/upstream/emscripten/em++.py" -O2 -std=c++20 -fno-exceptions -DNDEBUG \
  -sSTANDALONE_WASM=1 -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=33554432 --no-entry \
  -sEXPORTED_FUNCTIONS=_cr_count,_cr_name,_cr_render,_cr_data,_malloc,_free \
  tests/wasm/CoreRenderWasm.cpp engine/Core.cpp engine/SynthEngine.cpp engine/PianoEngine.cpp engine/DrumEngine.cpp engine/ToneEngine.cpp engine/Effects.cpp engine/SongSnapshot.cpp \
  -o web/spike/render.wasm
