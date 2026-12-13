#!/bin/sh
# Builds engine + C API to a standalone wasm (no JS glue). EMSDK = your emsdk folder.
EMSDK=${EMSDK:-/d/Git-Projects/emsdk}
export EM_CONFIG="$EMSDK/.emscripten"
export EMSDK_NODE="$EMSDK/node/24.19.0_64bit/node.exe"
"$EMSDK/python/3.13.3_64bit/python.exe" "$EMSDK/upstream/emscripten/em++.py" -O2 -std=c++20 -fno-exceptions -DNDEBUG \
  -sSTANDALONE_WASM=1 -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=33554432 --no-entry \
  -sEXPORTED_FUNCTIONS=_spike_init,_spike_left,_spike_right,_spike_render,_spike_note,_spike_instrument,_spike_play,_spike_master_peak,_spike_position,_spike_demo,_spike_load_json,_spike_load_snapshot,_spike_snapshot_roundtrip,_spike_load_flat,_malloc,_free \
  web/spike/spike.cpp web/spike/model.cpp engine/Core.cpp engine/SynthEngine.cpp engine/PianoEngine.cpp engine/DrumEngine.cpp engine/ToneEngine.cpp engine/Effects.cpp engine/SongSnapshot.cpp \
  -o web/spike/engine.wasm
