#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

// Song data model. All times are in beats (4/4, fixed tempo for now).

constexpr int maxTracks = 8;

struct Note
{
    double start = 0.0;    // relative to the start of its clip
    double length = 1.0;
    int pitch = 60;
    float velocity = 0.8f; // 0..1
};

struct Clip
{
    double start = 0.0;    // beats from the song start
    double length = 4.0;
    double patternLength = 0.0;   // > 0: the clip loops; its notes (one pattern of this length) repeat until the clip ends
    std::vector<Note> notes;
};

// Calls f(absoluteStartBeat, lengthInBeats, note) for every note the clip plays, repeats of a looped clip included.
template <class F>
void forEachClipNote(const Clip& c, F&& f)
{
    if (c.patternLength <= 0.0)
    {
        for (const auto& n : c.notes)
            f(c.start + n.start, n.length, n);
        return;
    }
    const int reps = (int) std::ceil(c.length / c.patternLength - 1.0e-9);
    for (int r = 0; r < reps; ++r)
        for (const auto& n : c.notes)
        {
            const double s = r * c.patternLength + n.start;
            if (s >= c.length - 1.0e-9)
                continue;
            f(c.start + s, std::min(n.length, c.length - s), n);
        }
}

// Turns a looped clip into a plain one with every repeat written out as real notes.
inline void bakeLoop(Clip& c)
{
    if (c.patternLength <= 0.0)
        return;
    std::vector<Note> baked;
    forEachClipNote(c, [&](double absStart, double length, const Note& n)
    {
        Note copy = n;
        copy.start = absStart - c.start;
        copy.length = length;
        baked.push_back(copy);
    });
    c.notes = std::move(baked);
    c.patternLength = 0.0;
}

enum class Instrument { synth, drums, piano, vst };   // vst = a hosted VST3 plugin (see Track::vstId)

// Insert effects run in order on a track's sound, before its level and mute.
enum class EffectType { none, delay, reverb, chorus, distortion, compressor, vst };
constexpr int maxEffects = 4;

struct EffectSlot
{
    EffectType type = EffectType::delay;
    bool bypass = false;
    float p[3] = { 0.5f, 0.5f, 0.5f };   // three 0..1 parameters; meaning depends on the type (see EffectInfo.h)

    // Only for EffectType::vst: which plugin, and its saved state (base64). `key` identifies the live plugin
    // instance of this slot while the app runs (not saved), so reordering or undo never mixes instances up.
    std::string vstId, vstName, vstState;
    int key = 0;
};

// Every track has its own instrument. cutoff/resonance mean "filter cutoff / resonance" for the
// synth and "tone / decay" for the drum machine and the piano.
struct Track
{
    std::string name = "Track 1";
    Instrument instrument = Instrument::synth;
    float cutoff = 0.65f;      // 0..1
    float resonance = 0.1f;    // 0..1
    float volume = 0.8f;       // 0..1
    float pan = 0.0f;          // -1 (left) .. +1 (right)
    bool mute = false;
    std::string vstId, vstName, vstState;   // only for Instrument::vst: plugin identifier, display name, saved state (base64)
    std::vector<EffectSlot> effects;   // up to maxEffects
    std::vector<Clip> clips;
};

struct Song
{
    double bpm = 120.0;
    float masterVolume = 1.0f;   // final output level, 0 .. 1
    std::vector<Track> tracks = std::vector<Track>(1);
};
