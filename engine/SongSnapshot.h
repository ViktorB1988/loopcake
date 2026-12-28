#pragma once

#include <cstddef>
#include <vector>
#include "Song.h"

// A flat, framework-free snapshot of everything the sound engine needs from a Song. The browser
// side (TypeScript owns the model) writes it as one Float64Array and the AudioWorklet reads it with
// read(); measured at ~0.04 ms for a typical song, versus ~6 ms for JSON parsed in wasm.
//
// Layout (all values are doubles; counts are exact integers; floats are stored as the double of the float):
//   [0] version (= 5)   [1] bpm   [2] masterVolume   [3] timeSigNum   [4] timeSigDen   [5] numTracks (at most maxTracks)
//   per track:
//     instrument (enum index, see Instrument)   cutoff  resonance  volume  pan  mute(0/1)
//     envCustom(0/1)  envA  envD  envS  envR
//     arpOn(0/1)  arpPattern  arpRate  arpOctaves  arpGate
//     sound patch: detune  spread  glide  lfoDelay  lfoFreq  lfoAmt  osc2Level  osc2Pitch  osc2Detune  extraFor  extra0..extra4
//     equalizer: on(0/1)  freq0..freq3  gain0..gain3
//     numEffects, then per effect: type (EffectType index)  bypass(0/1)  p0  p1  p2
//     numAutoPoints, then per point: beat  value
//     numLaneSets (at most 16), then per lane a "lane block" (below)
//     numLaneAuto (at most 16), then per lane: numPoints, then per point: beat  value
//     numClips, then per clip: start  length  patternLength  lane  muted(0/1)  arp(0/1)  <lane block of the clip's own settings>
//                              numNotes, then per note: start  length  pitch  velocity  flags: muted(0/1) + 2 * the hit's own drum settings (0: none)
//   lane block: muted(0/1)  volume  ownSound(0/1) cutoff resonance  envCustom(0/1) envA envD envS envR  ownPan(0/1) pan
//               ownArp(0/1) arpOn arpPattern arpRate arpOctaves arpGate  ownFx(0/1)  numEffects, then per effect as above
// Not part of it (not needed to make sound): names, colours, collapsed, VST state, minLanes, drum order, envelope stash, markers, sections.
namespace engine::snapshot
{
    constexpr double version = 5.0;

    void write(const Song& song, std::vector<double>& out);

    // Returns false (and leaves `song` untouched) if the data is truncated or inconsistent.
    bool read(const double* data, std::size_t count, Song& song);
}
