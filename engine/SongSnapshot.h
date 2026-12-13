#pragma once

#include <cstddef>
#include <vector>
#include "../Source/Song.h"

// A flat, framework-free snapshot of everything the sound engine needs from a Song. The browser
// side (TypeScript owns the model) writes it as one Float64Array and the AudioWorklet reads it with
// read(); measured at ~0.04 ms for a typical song, versus ~6 ms for JSON parsed in wasm.
//
// Layout (all values are doubles; counts are exact integers; floats are stored as the double of the float):
//   [0] version (= 1)   [1] bpm   [2] masterVolume   [3] numTracks (at most maxTracks)
//   per track:
//     instrument (enum index, see Instrument)   cutoff  resonance  volume  pan  mute(0/1)
//     envCustom(0/1)  envA  envD  envS  envR
//     arpOn(0/1)  arpPattern  arpRate  arpOctaves  arpGate
//     numEffects, then per effect: type (EffectType index)  bypass(0/1)  p0  p1  p2
//     numAutoPoints, then per point: beat  value
//     numClips, then per clip: start  length  patternLength  numNotes, then per note: start  length  pitch  velocity
// Not part of it (not needed to make sound): names, colours, collapsed, VST state, lanes, envelope stash.
namespace engine::snapshot
{
    constexpr double version = 1.0;

    void write(const Song& song, std::vector<double>& out);

    // Returns false (and leaves `song` untouched) if the data is truncated or inconsistent.
    bool read(const double* data, std::size_t count, Song& song);
}
