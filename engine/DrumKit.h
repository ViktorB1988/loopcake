#pragma once

// The built-in drum machine has 16 pads, laid out like an MPC: MIDI notes 36..51.
// Every other note wraps around onto the same 16 sounds, so any key makes a sound.
constexpr int drumFirstNote = 36;
constexpr int drumPads = 16;

inline int drumIndex(int pitch)
{
    return ((pitch - drumFirstNote) % drumPads + drumPads) % drumPads;
}

inline const char* drumName(int index)
{
    static const char* names[drumPads] = {
        "Kick", "Snare", "Rim", "Clap", "Closed Hat", "Open Hat", "Low Tom", "Mid Tom",
        "High Tom", "Crash", "Ride", "Cowbell", "808 Kick", "Snare 2", "Conga", "Shaker" };
    return names[index];
}
