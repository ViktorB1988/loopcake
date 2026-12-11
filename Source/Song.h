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

// Clips on one track never overlap. These helpers keep it that way.
// freeClipStart: the start closest to the wanted one where a clip of this length fits between the other clips
// (ignoring clip number `ignore`). With onlyAfter it never goes left of the wanted start.
inline double freeClipStart(const std::vector<Clip>& clips, double start, double length, int ignore, bool onlyAfter = false)
{
    constexpr double eps = 1.0e-9;
    start = std::max(0.0, start);
    auto fits = [&](double s)
    {
        if (s < -eps || (onlyAfter && s < start - eps))
            return false;
        for (int i = 0; i < (int) clips.size(); ++i)
            if (i != ignore && s < clips[(size_t) i].start + clips[(size_t) i].length - eps && s + length > clips[(size_t) i].start + eps)
                return false;
        return true;
    };
    if (fits(start))
        return start;
    double best = -1.0, bestDist = 1.0e18;
    auto consider = [&](double s)
    {
        if (fits(s) && std::abs(s - start) < bestDist) { best = s; bestDist = std::abs(s - start); }
    };
    consider(0.0);
    for (int i = 0; i < (int) clips.size(); ++i)
    {
        if (i == ignore) continue;
        consider(clips[(size_t) i].start + clips[(size_t) i].length);   // right after it
        consider(clips[(size_t) i].start - length);                      // right before it
    }
    return best >= 0.0 ? best : start;
}

// Limits a new extent [start, end] of clip `index` so that it does not run into its neighbours.
inline void clampClipExtent(const std::vector<Clip>& clips, int index, double& start, double& end)
{
    const auto& c = clips[(size_t) index];
    double prevEnd = 0.0, nextStart = 1.0e18;
    for (int i = 0; i < (int) clips.size(); ++i)
    {
        if (i == index) continue;
        const double s = clips[(size_t) i].start, e = s + clips[(size_t) i].length;
        if (e <= c.start + 1.0e-9)              prevEnd = std::max(prevEnd, e);
        if (s >= c.start + c.length - 1.0e-9)   nextStart = std::min(nextStart, s);
    }
    start = std::max(start, prevEnd);
    end = std::min(end, nextStart);
}

// Calls f(absoluteStartBeat, lengthInBeats, note) for every note the clip plays, repeats of a looped clip included.
template <class F>
void forEachClipNote(const Clip& c, F&& f)
{
    if (c.patternLength <= 0.0)
    {
        // Notes outside the clip (after shrinking it) are kept in the data but are silent and not shown.
        for (const auto& n : c.notes)
        {
            if (n.start < -1.0e-9 || n.start >= c.length - 1.0e-9)
                continue;
            f(c.start + n.start, std::min(n.length, c.length - n.start), n);
        }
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

enum class Instrument { synth, drums, piano, vst,   // vst = a hosted VST3 plugin (see Track::vstId)
                        bass, organ, pluck, strings, bell, lead,     // the extra built-in sounds (ToneEngine)
                        subBass, acidBass, brass, sawLead, chip, warmPad, vibes, marimba, kalimba, harp, flute };

inline bool isToneInstrument(Instrument i) { return (int) i >= (int) Instrument::bass; }

inline const char* instrumentLabel(Instrument i)
{
    switch (i)
    {
        case Instrument::synth:   return "Synth";
        case Instrument::drums:   return "Drum machine";
        case Instrument::piano:   return "Piano";
        case Instrument::vst:     return "VST3";
        case Instrument::bass:    return "Bass";
        case Instrument::organ:   return "Organ";
        case Instrument::pluck:   return "Pluck";
        case Instrument::strings: return "Strings";
        case Instrument::bell:    return "Bell";
        case Instrument::lead:    return "Lead";
        case Instrument::subBass: return "Sub bass";
        case Instrument::acidBass:return "Acid bass";
        case Instrument::brass:   return "Brass";
        case Instrument::sawLead: return "Saw lead";
        case Instrument::chip:    return "Chip lead";
        case Instrument::warmPad: return "Warm pad";
        case Instrument::vibes:   return "Vibraphone";
        case Instrument::marimba: return "Marimba";
        case Instrument::kalimba: return "Kalimba";
        case Instrument::harp:    return "Harp";
        case Instrument::flute:   return "Flute";
    }
    return "Synth";
}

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
