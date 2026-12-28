#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

// The built-in drum machine has 16 pads, laid out like an MPC: MIDI notes 36..51.
// Every other note wraps around onto the same 16 sounds, so any key makes a sound.
constexpr int drumFirstNote = 36;
constexpr int drumPads = 16;
// Sounds a pad can play: 0..15 are the pads' own, the rest can be put on any of them.
constexpr int drumSounds = 32;

inline int drumIndex(int pitch)
{
    return ((pitch - drumFirstNote) % drumPads + drumPads) % drumPads;
}

inline const char* drumName(int index)
{
    static const char* names[drumSounds] = {
        "Kick", "Snare", "Rim", "Clap", "Closed Hat", "Open Hat", "Low Tom", "Mid Tom",
        "High Tom", "Crash", "Ride", "Cowbell", "808 Kick", "Snare 2", "Conga", "Shaker",
        "Punchy Kick", "Sub Kick", "Hard Kick", "Brush Snare", "808 Snare", "Snap", "Pedal Hat", "808 Hat",
        "Splash", "China", "Ride Bell", "Tambourine", "Clave", "Woodblock", "Bongo", "Triangle" };
    return names[index];
}

// How a pad sounds: one of the 16 built-in drums, changed. The defaults leave it as it is.
struct DrumSound
{
    int base = 0;           // which built-in drum it is made from
    float tune = 0.0f;      // semitones, down is deeper
    float length = 1.0f;    // how long it rings: 0.25 .. 3
    float bright = 1.0f;    // 0 dull .. 1 open
    float click = 0.0f;     // an extra knock at the start: 0 .. 1
    float level = 1.0f;     // 0 .. 1.5
};

// A single hit may sound different from its pad: the five settings in one number (in whole slider steps), which a note
// carries along. 0: as the pad sounds.
inline std::uint64_t packDrumTone(const DrumSound& s)
{
    auto step = [](float v, int lo, int hi) { return (std::uint64_t) (std::clamp((int) std::lround(v), lo, hi) - lo); };
    return 1u | step(s.tune, -24, 12) << 1 | step(s.length * 100.0f, 25, 300) << 7 | step(s.bright * 100.0f, 0, 100) << 16
              | step(s.click * 100.0f, 0, 100) << 23 | step(s.level * 100.0f, 0, 150) << 30;
}
// Puts the settings of `tone` on `s` (which sound it is made from stays).
inline void applyDrumTone(std::uint64_t tone, DrumSound& s)
{
    if (tone == 0)
        return;
    auto at = [tone](int shift, int bits) { return (float) ((tone >> shift) & ((1u << bits) - 1)); };
    s.tune = std::clamp(at(1, 6) - 24.0f, -24.0f, 12.0f);
    s.length = std::clamp((at(7, 9) + 25.0f) / 100.0f, 0.25f, 3.0f);
    s.bright = std::clamp(at(16, 7) / 100.0f, 0.0f, 1.0f);
    s.click = std::clamp(at(23, 7) / 100.0f, 0.0f, 1.0f);
    s.level = std::clamp(at(30, 8) / 100.0f, 0.0f, 1.5f);
}

// The one drum kit of the app: what each of the 16 notes sounds like, for every drum track. Set on the control side,
// read by the engines when a note starts.
namespace drumkit
{
    struct Slot
    {
        std::atomic<int> base { -1 };   // -1: the pad's own built-in drum
        std::atomic<float> tune { 0.0f }, length { 1.0f }, bright { 1.0f }, click { 0.0f }, level { 1.0f };
    };
    inline Slot slots[drumPads];

    inline DrumSound get(int i)
    {
        const auto& s = slots[i];
        const int base = s.base.load();
        return { base < 0 || base >= drumSounds ? i : base, s.tune.load(), s.length.load(), s.bright.load(), s.click.load(), s.level.load() };
    }
    inline void set(int i, const DrumSound& d)
    {
        auto& s = slots[i];
        s.base = d.base; s.tune = d.tune; s.length = d.length; s.bright = d.bright; s.click = d.click; s.level = d.level;
    }
}
