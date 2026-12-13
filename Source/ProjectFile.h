#pragma once

#include <juce_core/juce_core.h>
#include "../engine/Song.h"

// Project files are plain JSON (.dawproj), so they are readable and diff-able:
//   { "version": 2, "bpm": 120,
//     "tracks": [ { "name": "Track 1", "instrument": "synth" | "drums" | "piano" | "vst" (+ "vstId", "vstName", "vstState"), "cutoff": 0.65, "resonance": 0.1, "volume": 0.8, "mute": false,
//                   "effects": [ { "type": "delay", "bypass": false, "p": [0.5, 0.35, 0.3] } ],
//                   "clips": [ { "start": 0, "length": 4, "notes": [[start, length, pitch, velocity], ...] } ] } ] }
// Version 1 files (filter values at the top level, no per-track settings) are still read.
namespace ProjectFile
{
    juce::String toJson(const Song& song);

    // Returns false if the text is not a valid project; the song is untouched in that case.
    bool fromJson(const juce::String& json, Song& song);
}
