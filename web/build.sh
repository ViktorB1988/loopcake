#!/bin/sh
# Builds the web engine (engine/ + web/host/host.cpp) to web/host/engine.wasm. EMSDK = your emsdk folder.
# Uses em++ from PATH if there is one (the server's build container), else the local Windows emsdk.
cd "$(dirname "$0")/.."
if command -v em++ >/dev/null 2>&1; then
  EMXX() { em++ "$@"; }
else
  EMSDK=${EMSDK:-/d/Git-Projects/emsdk}
  export EM_CONFIG="$EMSDK/.emscripten"
  export EMSDK_NODE="$EMSDK/node/24.19.0_64bit/node.exe"
  EMXX() { "$EMSDK/python/3.13.3_64bit/python.exe" "$EMSDK/upstream/emscripten/em++.py" "$@"; }
fi
EMXX -O2 -std=c++20 -fno-exceptions -DNDEBUG \
  -sSTANDALONE_WASM=1 -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=33554432 --no-entry \
  -sEXPORTED_FUNCTIONS=_host_init,_host_left,_host_right,_host_render,_host_load_snapshot,_host_set_playing,_host_set_recording,_host_set_song_silent,_host_set_metronome,_host_set_click_step,_host_set_count_in_end,_host_set_position,_host_set_master,_host_set_drum,_host_set_armed,_host_set_solo_track,_host_panic,_host_set_loop,_host_loop_passes,_host_solo_clear,_host_solo_add,_host_solo_commit,_host_midi,_host_set_midi_latency,_host_position,_host_track_peak,_host_master_peak,_host_arp_levels,_host_is_note_held,_host_take_recorded,_malloc,_free \
  web/host/host.cpp engine/Core.cpp engine/SynthEngine.cpp engine/PianoEngine.cpp engine/DrumEngine.cpp engine/ToneEngine.cpp engine/Effects.cpp engine/SongSnapshot.cpp \
  -o web/host/engine.wasm
