#pragma once

#include "TrackEq.h"
#include "Music.h"
#include "MidiEvent.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

// Song data model. All times are in beats (fixed tempo; the time signature only changes where bars start).

constexpr int maxTracks = 16;

struct Note
{
    double start = 0.0;    // relative to the start of its clip
    double length = 1.0;
    int pitch = 60;
    float velocity = 0.8f; // 0..1
    bool muted = false;    // a muted note stays in the clip but is not played
    std::uint64_t tone = 0;   // drums: this hit's own settings (see packDrumTone); 0: as its pad sounds
    int src = -1;          // only while several clips are edited together (ClipGroup): which clip of the group the note belongs to; never saved
    bool looped = false;   // only while single notes are looped on their own: this is one of them; never saved
};

enum class Instrument { synth, drums, piano, vst,   // vst = a hosted VST3 plugin (see Track::vstId)
                        bass, organ, pluck, strings, bell, lead,     // the extra built-in sounds (ToneEngine)
                        subBass, acidBass, brass, sawLead, chip, warmPad, vibes, marimba, kalimba, harp, flute,
                        drone, glassPad, choirPad, shimmerPad, darkPad, airPad, bowed, crystal,
                        acidSquare, acidLead, squelch, acidStab, raveStab, acidPluck,
                        aurora, tapePad, cathedral, frozen, nebula, musicBox,          // more ambient
                        whiteNoise, pinkNoise, brownNoise, wind, waves, steam, crackle,
                        reeseBass, fmBass, moogBass, wobbleBass, rumbleBass, pluckBass,
                        clarinet, oboe, bassoon, saxophone, trumpet, trombone, frenchHorn, recorder, panFlute,    // wood and brass
                        xylophone, woodBlock, templeBlock, logDrum, claves,     // wooden percussion
                        bloom,
                        neonBrass, syncLead, chromeBass, hologram, megacity,   // cyberpunk
                        airRaid, brokenRadio, doomBell, ironClang, reactorHum,   // dystopian
                        analogBrass, brassStab, braam, softBrass, laserBrass,   // synth brass
                        theremin, ghostChoir, hauntedBox, whispers, glassHarmonica,   // eerie
                        paChime };   // (new sounds go at the end; the last one is `lastInstrument`)

constexpr Instrument lastInstrument = Instrument::paChime;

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
        case Instrument::drone:     return "Drone";
        case Instrument::glassPad:  return "Glass pad";
        case Instrument::choirPad:  return "Choir pad";
        case Instrument::shimmerPad:return "Shimmer";
        case Instrument::darkPad:   return "Dark pad";
        case Instrument::airPad:    return "Air pad";
        case Instrument::bowed:     return "Bowed pad";
        case Instrument::crystal:   return "Crystal";
        case Instrument::acidSquare:return "Acid square";
        case Instrument::acidLead:  return "Acid lead";
        case Instrument::squelch:   return "Squelch";
        case Instrument::acidStab:  return "Acid stab";
        case Instrument::raveStab:  return "Rave stab";
        case Instrument::acidPluck: return "Acid pluck";
        case Instrument::aurora:     return "Aurora";
        case Instrument::tapePad:    return "Tape pad";
        case Instrument::cathedral:  return "Cathedral";
        case Instrument::frozen:     return "Frozen";
        case Instrument::nebula:     return "Nebula";
        case Instrument::musicBox:   return "Music box";
        case Instrument::whiteNoise: return "White noise";
        case Instrument::pinkNoise:  return "Pink noise";
        case Instrument::brownNoise: return "Brown noise";
        case Instrument::wind:       return "Wind";
        case Instrument::waves:      return "Waves";
        case Instrument::steam:      return "Steam";
        case Instrument::crackle:    return "Crackle";
        case Instrument::reeseBass:  return "Reese bass";
        case Instrument::fmBass:     return "FM bass";
        case Instrument::moogBass:   return "Moog bass";
        case Instrument::wobbleBass: return "Wobble bass";
        case Instrument::rumbleBass: return "Rumble bass";
        case Instrument::pluckBass:  return "Pluck bass";
        case Instrument::clarinet:   return "Clarinet";
        case Instrument::oboe:       return "Oboe";
        case Instrument::bassoon:    return "Bassoon";
        case Instrument::saxophone:  return "Saxophone";
        case Instrument::trumpet:    return "Trumpet";
        case Instrument::trombone:   return "Trombone";
        case Instrument::frenchHorn: return "French horn";
        case Instrument::recorder:   return "Recorder";
        case Instrument::panFlute:   return "Pan flute";
        case Instrument::xylophone:  return "Xylophone";
        case Instrument::woodBlock:  return "Wood block";
        case Instrument::templeBlock:return "Temple block";
        case Instrument::logDrum:    return "Log drum";
        case Instrument::claves:     return "Claves";
        case Instrument::bloom:      return "Bloom";
        case Instrument::neonBrass:  return "Neon brass";
        case Instrument::syncLead:   return "Sync lead";
        case Instrument::chromeBass: return "Chrome bass";
        case Instrument::hologram:   return "Hologram";
        case Instrument::megacity:   return "Megacity drone";
        case Instrument::airRaid:    return "Air raid siren";
        case Instrument::brokenRadio: return "Broken radio";
        case Instrument::doomBell:   return "Doom bell";
        case Instrument::ironClang:  return "Iron clang";
        case Instrument::reactorHum: return "Reactor hum";
        case Instrument::analogBrass: return "Analog brass";
        case Instrument::brassStab:  return "Brass stab";
        case Instrument::braam:      return "Braam";
        case Instrument::softBrass:  return "Soft brass";
        case Instrument::laserBrass: return "Laser brass";
        case Instrument::theremin:   return "Theremin";
        case Instrument::ghostChoir: return "Ghost choir";
        case Instrument::hauntedBox: return "Haunted music box";
        case Instrument::whispers:   return "Whispers";
        case Instrument::glassHarmonica: return "Glass harmonica";
        case Instrument::paChime:    return "PA chime";
    }
    return "Synth";
}

// Insert effects run in order on a track's sound, before its level and mute.
enum class EffectType { none, delay, reverb, chorus, distortion, compressor, vst };
constexpr int maxEffects = 8;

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

// Volume automation: a line over time (0..1, a multiplier of the track fader). No points = no automation.
struct AutoPoint
{
    double beat = 0.0;
    float value = 1.0f;
};

inline float autoVolumeAt(const std::vector<AutoPoint>& p, double beat)
{
    if (p.empty())
        return 1.0f;
    if (beat <= p.front().beat)
        return p.front().value;
    if (beat >= p.back().beat)
        return p.back().value;
    for (size_t i = 1; i < p.size(); ++i)
        if (beat < p[i].beat)
        {
            const double span = p[i].beat - p[i - 1].beat;
            const double f = span > 1.0e-9 ? (beat - p[i - 1].beat) / span : 1.0;
            return (float) (p[i - 1].value + f * (p[i].value - p[i - 1].value));
        }
    return p.back().value;
}

// Arpeggiator (a per-track MIDI effect in front of the instrument).
struct Arp
{
    bool on = false;
    int pattern = 0;     // see arpPatternName
    int rate = 2;        // see arpRateName (2 = 1/16)
    int octaves = 1;     // 1 .. 3
    float gate = 0.6f;   // 0.1 .. 1: how much of each step the note sounds
};
constexpr int arpNumRates = 11, arpNumPatterns = 10;
// Rate indices (saved in projects, so only ever append): 0 1/4, 1 1/8, 2 1/16, 3 1/32, 4 1/2, 5 1/4T, 6 1/8T, 7 1/16T, 8 1/8., 9 1/4., 10 1/16.
inline double arpStepBeats(int rate)
{
    static const double v[arpNumRates] = { 1.0, 0.5, 0.25, 0.125, 2.0, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0, 0.75, 1.5, 0.375 };
    return v[std::clamp(rate, 0, arpNumRates - 1)];
}
inline const char* arpRateName(int rate)
{
    static const char* n[arpNumRates] = { "1/4", "1/8", "1/16", "1/32", "1/2", "1/4 triplet", "1/8 triplet", "1/16 triplet", "1/8 dotted", "1/4 dotted", "1/16 dotted" };
    return n[std::clamp(rate, 0, arpNumRates - 1)];
}
inline const char* arpPatternName(int p)
{
    static const char* n[arpNumPatterns] = { "Up", "Down", "Up and down", "Random", "As played", "Down and up",
                                             "Up and down (ends twice)", "Converge (outside in)", "Diverge (inside out)", "Chord (all at once)" };
    return n[std::clamp(p, 0, arpNumPatterns - 1)];
}
// Which of the `size` notes (sorted low to high, or in playing order for "as played") sounds at this step.
template <class Rng>
inline int arpPick(int pattern, int step, int size, Rng& rng)   // rng needs nextInt(n): juce::Random or engine::Rng
{
    if (size <= 1)
        return 0;
    const int period = std::max(1, 2 * size - 2);
    switch (pattern)
    {
        case 1:  return size - 1 - (step % size);
        case 2:  { const int q = step % period; return q < size ? q : period - q; }
        case 3:  return rng.nextInt(size);
        case 5:  { const int q = step % period; return size - 1 - (q < size ? q : period - q); }
        case 6:  { const int q = step % (2 * size); return q < size ? q : 2 * size - 1 - q; }
        case 7:  { const int k = step % size; return k % 2 == 0 ? k / 2 : size - 1 - k / 2; }
        case 8:  { const int k = size - 1 - (step % size); return k % 2 == 0 ? k / 2 : size - 1 - k / 2; }
        default: return step % size;
    }
}

// Envelope override of a track's instrument (attack, decay, release in seconds, sustain 0..1).
// Only the synth and the built-in ToneEngine sounds use it (not the drum machine, the piano or VST plugins).
struct Env
{
    bool custom = false;   // false: the instrument's own envelope
    float attack = 0.01f, decay = 0.2f, sustain = 0.7f, release = 0.3f;
};
// The instrument's own envelope (what you hear without a custom one). Defined in ToneEngine.cpp; `decay` is the track's Decay bar.
Env instrumentDefaultEnv(Instrument i, float decay);
inline bool instrumentHasEnvelope(Instrument i) { return i == Instrument::synth || isToneInstrument(i); }

// A take lane can have sound settings of its own; whatever it does not override follows the track.
struct LaneSettings
{
    bool ownSound = false;                      // own filter (cutoff / resonance) and envelope
    float cutoff = 0.65f, resonance = 0.1f;
    Env env;
    bool ownPan = false;                        // own balance, applied to the lane before the track's effects and pan
    float pan = 0.0f;
    bool ownFx = false;                         // own insert effects (built-in ones) INSTEAD of the track's
    std::vector<EffectSlot> effects;
    bool ownArp = false;                        // own arpeggiator
    Arp arp;
    bool muted = false;                         // the whole lane is silent (its clips stay)
    float volume = 1.0f;                        // the lane's own fader, on top of the track's
    bool any() const { return ownSound || ownPan || ownFx || ownArp; }   // (own engines are needed for these; a mute is not one of them)
    bool isDefault() const { return !any() && !muted && volume == 1.0f; }
};

struct Clip
{
    double start = 0.0;    // beats from the song start
    double length = 4.0;
    double patternLength = 0.0;   // > 0: the clip loops; its notes (one pattern of this length) repeat until the clip ends
    std::string name;      // optional title (empty: "Clip n" / "Take n")
    bool arp = false;      // the clip's notes are arpeggiated (with the arpeggiator settings of its lane / track, even while that is switched off)
    bool muted = false;    // the clip is not played
    LaneSettings over;     // sound settings of this clip alone (ownSound / ownPan / ownArp / ownFx; they win over the lane's and the track's)
    bool fresh = false;    // not saved: a take of the running loop recording (silent until the recording ends)
    int lane = 0;          // take lane: clips on different lanes may overlap in time (see tidyTakes)
    std::vector<Note> notes;
};

// Clips on one track never overlap. These helpers keep it that way.
// freeClipStart: the start closest to the wanted one where a clip of this length fits between the other clips
// (ignoring clip number `ignore`). With onlyAfter it never goes left of the wanted start.
inline double freeClipStart(const std::vector<Clip>& clips, double start, double length, int ignore, bool onlyAfter = false, int lane = 0)
{
    constexpr double eps = 1.0e-9;
    start = std::max(0.0, start);
    auto fits = [&](double s)
    {
        if (s < -eps || (onlyAfter && s < start - eps))
            return false;
        for (int i = 0; i < (int) clips.size(); ++i)
            if (i != ignore && clips[(size_t) i].lane == lane && s < clips[(size_t) i].start + clips[(size_t) i].length - eps && s + length > clips[(size_t) i].start + eps)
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
        if (i == ignore || clips[(size_t) i].lane != lane) continue;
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
        if (i == index || clips[(size_t) i].lane != c.lane) continue;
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

// Copies of clips do not take part in the loop of single notes.
inline void clearLooped(Clip& c)
{
    for (auto& n : c.notes)
        n.looped = false;
}

constexpr int numSoundExtras = 5;

// The extra sound controls of the built-in instruments (not the drum machine), all 0..1. The defaults leave the sound as it is.
struct SoundPatch
{
    float detune = 0.0f, spread = 0.0f;                        // two detuned copies and how far apart they sit
    float glide = 0.0f;                                        // slide from the previous note
    float lfoDelay = 0.0f, lfoFreq = 0.4f, lfoAmt = 0.0f;      // pitch LFO (vibrato)
    float osc2Level = 0.0f, osc2Pitch = 0.5f, osc2Detune = 0.5f;   // second oscillator: pitch -24..+24 semitones, detune -50..+50 cents
    float extra[numSoundExtras] = { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f };   // the instrument's own settings (InstrumentExtras.h); -1 = standard
    int extraFor = -1;                                             // the instrument they were set for
};

// Every track has its own instrument. cutoff/resonance mean "filter cutoff / resonance" for the
// synth and "tone / decay" for the drum machine and the piano.
// Track and lane faders reach +12 dB. Along a fader: the gain itself up to 0 dB (at three quarters), decibels above it.
constexpr float maxVolume = 3.9810717f, unityFader = 0.75f;

inline float faderToGain(float position)
{
    position = std::clamp(position, 0.0f, 1.0f);
    return position <= unityFader ? position / unityFader : std::pow(10.0f, (position - unityFader) / (1.0f - unityFader) * 12.0f / 20.0f);
}

inline float gainToFader(float gain)
{
    gain = std::clamp(gain, 0.0f, maxVolume);
    return gain <= 1.0f ? gain * unityFader : unityFader + 20.0f * std::log10(gain) / 12.0f * (1.0f - unityFader);
}

struct Track
{
    std::string name = "Track 1";
    Instrument instrument = Instrument::synth;
    float cutoff = 0.65f;      // 0..1
    float resonance = 0.1f;    // 0..1
    float volume = 0.8f;       // gain, 0 .. maxVolume
    float pan = 0.0f;          // -1 (left) .. +1 (right)
    bool mute = false;
    std::string vstId, vstName, vstState;   // only for Instrument::vst: plugin identifier, display name, saved state (base64)
    std::vector<EffectSlot> effects;   // up to maxEffects
    std::vector<Clip> clips;
    std::vector<AutoPoint> volumeAuto;   // sorted by beat
    std::vector<LaneSettings> laneSet;   // optional own sound / pan / effects per take lane (index = lane)
    std::vector<std::vector<AutoPoint>> laneAuto;   // optional volume line per take lane (index = lane); a lane with a line is mixed on its own
    Arp arp;
    bool collapsed = false;               // shown as a slim row in the timeline
    int loopTag = 0;                      // not saved: marks the track Loop is set on as a whole (or one of its lanes)
    std::vector<int> drumOrder;           // drum tracks: the pad shown on each row of the Notes / Steps view, lowest row first (empty = standard order)
    int minLanes = 1;                     // lanes added by hand stay, even without clips
    int autoSlot = -1;                    // saved: the palette slot this track was given for "different colour per track" (stays with the track)
    int autoColour = -1;                  // not saved: the colour a track gets by itself when "different colour per track" is on
    int colour = -1;                      // colour swatch (see Palette); -1 = the default colour, the same for every track
    Env env;                              // envelope of the current instrument
    SoundPatch patch;
    Eq eq;                                // the equalizer of the Sound view
    std::vector<std::pair<int, Env>> envStash;   // custom envelopes of the other instruments this track used (instrument id, env)
};

// The tone a built-in instrument starts with: filter cutoff / resonance of the synth, tone / decay of the others.
inline void startingTone(Instrument i, float& cutoff, float& resonance)
{
    switch (i)
    {
        case Instrument::synth:   cutoff = 0.65f; resonance = 0.1f; break;
        case Instrument::drums:   cutoff = 1.0f;  resonance = 0.5f; break;
        case Instrument::piano:   cutoff = 0.5f;  resonance = 0.5f; break;
        case Instrument::vst:     break;
        case Instrument::bass:    cutoff = 0.45f; resonance = 0.4f; break;
        case Instrument::organ:   cutoff = 0.6f;  resonance = 0.5f; break;
        case Instrument::pluck:   cutoff = 0.7f;  resonance = 0.6f; break;
        case Instrument::strings: cutoff = 0.6f;  resonance = 0.5f; break;
        case Instrument::bell:    cutoff = 0.5f;  resonance = 0.5f; break;
        case Instrument::lead:    cutoff = 0.7f;  resonance = 0.3f; break;
        case Instrument::whiteNoise: case Instrument::pinkNoise: case Instrument::brownNoise:
        case Instrument::steam:      case Instrument::crackle:
            cutoff = 0.9f; resonance = 0.5f; break;
        default: cutoff = 0.55f; resonance = 0.5f; break;
    }
}

inline int effectiveColour(const Track& t) { return t.colour >= 0 ? t.colour : t.autoColour; }   // -1: the default colour

inline const LaneSettings& laneSettingsOf(const Track& t, int lane)
{
    static const LaneSettings none;
    return lane >= 0 && lane < (int) t.laneSet.size() ? t.laneSet[(size_t) lane] : none;
}
inline bool clipSilent(const Track& t, const Clip& c) { return c.muted || laneSettingsOf(t, c.lane).muted; }   // a muted clip or a muted lane
inline LaneSettings& laneSettingsFor(Track& t, int lane)   // creates the entry
{
    if ((int) t.laneSet.size() <= lane)
        t.laneSet.resize((size_t) lane + 1);
    return t.laneSet[(size_t) lane];
}
inline const std::vector<AutoPoint>& laneAutoOf(const Track& t, int lane)
{
    static const std::vector<AutoPoint> none;
    return lane >= 0 && lane < (int) t.laneAuto.size() ? t.laneAuto[(size_t) lane] : none;
}
// A lane that has a volume line or own settings is played by engines of its own (see Core).
inline bool laneHasOwnEngines(const Track& t, int lane) { return !laneAutoOf(t, lane).empty() || laneSettingsOf(t, lane).any() || laneSettingsOf(t, lane).volume != 1.0f; }

// ---- Engine slots. Core plays a track through its own engines plus up to 32 extra sets ("slots"): slots 0..15 are take lanes with
// settings or a volume line, slots 16..31 are single clips with sound settings of their own (the first 16 of the track, by clip number).
constexpr int laneSlots = 16, maxSlots = 32;
inline bool clipOverrides(const Clip& c) { return c.over.ownSound || c.over.ownPan || c.over.ownArp || c.over.ownFx; }
inline int clipSlot(const Track& t, int ci)
{
    const auto& c = t.clips[(size_t) ci];
    if (clipOverrides(c))
    {
        int rank = 0;
        for (int j = 0; j < ci; ++j)
            rank += clipOverrides(t.clips[(size_t) j]) ? 1 : 0;
        if (rank < maxSlots - laneSlots)
            return laneSlots + rank;
    }
    return std::min(c.lane, laneSlots - 1);
}
inline const Clip* clipOfSlot(const Track& t, int slot)
{
    int rank = slot - laneSlots;
    for (const auto& c : t.clips)
        if (clipOverrides(c) && rank-- == 0)
            return &c;
    return nullptr;
}
inline int slotLane(const Track& t, int slot)
{
    if (slot < laneSlots)
        return slot;
    const Clip* c = clipOfSlot(t, slot);
    return c != nullptr ? std::min(c->lane, laneSlots - 1) : 0;
}
inline bool slotHasEngines(const Track& t, int slot)
{
    return slot < laneSlots ? laneHasOwnEngines(t, slot) : clipOfSlot(t, slot) != nullptr;
}
// What a slot plays with: its lane's settings, replaced part by part by the clip's own ones. (No allocation: usable on the audio thread.)
struct SlotCfg
{
    bool ownSound = false;
    float cutoff = 0.65f, resonance = 0.1f;
    Env env;
    bool ownPan = false;
    float pan = 0.0f;
    bool ownFx = false;
    const std::vector<EffectSlot>* effects = nullptr;
    bool ownArp = false;
    Arp arp;
};
inline SlotCfg slotCfg(const Track& t, int slot)
{
    const Clip* clip = slot >= laneSlots ? clipOfSlot(t, slot) : nullptr;
    const auto& L = laneSettingsOf(t, slotLane(t, slot));
    SlotCfg c;
    c.ownSound = L.ownSound; c.cutoff = L.cutoff; c.resonance = L.resonance; c.env = L.env;
    c.ownPan = L.ownPan; c.pan = L.pan;
    c.ownFx = L.ownFx; c.effects = &L.effects;
    c.ownArp = L.ownArp; c.arp = L.arp;
    if (clip != nullptr)
    {
        const auto& o = clip->over;
        if (o.ownSound) { c.ownSound = true; c.cutoff = o.cutoff; c.resonance = o.resonance; c.env = o.env; }
        if (o.ownPan)   { c.ownPan = true; c.pan = o.pan; }
        if (o.ownArp)   { c.ownArp = true; c.arp = o.arp; }
        if (o.ownFx)    { c.ownFx = true; c.effects = &o.effects; }
    }
    return c;
}
// Does a clip with ARP enabled overlap [a0, a1) on one of the slots in `slotMask`? (Core: the arpeggiator must keep running for it.)
inline bool arpClipActive(const Track& t, double a0, double a1, unsigned slotMask)
{
    for (int i = 0; i < (int) t.clips.size(); ++i)
    {
        const auto& c = t.clips[(size_t) i];
        if (c.arp && c.start < a1 && c.start + c.length > a0 && !clipSilent(t, c) && ((slotMask >> clipSlot(t, i)) & 1u) != 0)
            return true;
    }
    return false;
}

// Are the notes of this clip played through an arpeggiator (the clip's own switch, its lane's settings or the track's)?
inline bool arpAffects(const Track& t, int clip)
{
    if (clip < 0 || clip >= (int) t.clips.size())
        return false;
    if (t.clips[(size_t) clip].arp)
        return true;
    const auto cfg = slotCfg(t, clipSlot(t, clip));
    return cfg.ownArp ? cfg.arp.on : t.arp.on;
}

// The Windows app has no ARP switch on a clip any more (the clip's sound settings override the arpeggiator instead): a clip
// saved with it becomes an override where it would otherwise stop being arpeggiated. An override that is already there wins.
inline void clipArpToOverride(Track& t)
{
    for (auto& c : t.clips)
    {
        if (! c.arp)
            continue;
        c.arp = false;
        const auto& lane = laneSettingsOf(t, c.lane);
        const Arp& followed = lane.ownArp ? lane.arp : t.arp;
        if (c.over.ownArp || followed.on)
            continue;
        c.over.ownArp = true;
        c.over.arp = followed;
        c.over.arp.on = true;
    }
}

// ---- Takes: clips of one track that overlap in time sit on separate lanes.
inline bool clipsOverlap(const Clip& a, const Clip& b)
{
    return a.start < b.start + b.length - 1.0e-9 && b.start < a.start + a.length - 1.0e-9;
}

// Keeps the lanes consistent: clips on the same lane never overlap (a clip that would is moved to the next lane that is free),
// Lanes without any clip stay (they are empty lanes the user can fill or delete), so a clip can be moved down to a free lane.
inline void tidyTakes(Track& track)
{
    auto& clips = track.clips;
    std::vector<int> order(clips.size());
    for (int i = 0; i < (int) clips.size(); ++i) order[(size_t) i] = i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b)
    {
        const auto& x = clips[(size_t) a]; const auto& y = clips[(size_t) b];
        return x.lane != y.lane ? x.lane < y.lane : x.start < y.start;
    });
    std::vector<std::vector<int>> placed;
    for (int i : order)
    {
        int lane = std::max(0, clips[(size_t) i].lane);
        for (;; ++lane)
        {
            if (lane >= (int) placed.size()) placed.resize((size_t) lane + 1);
            bool free = true;
            for (int j : placed[(size_t) lane])
                if (clipsOverlap(clips[(size_t) i], clips[(size_t) j])) { free = false; break; }
            if (free) break;
        }
        placed[(size_t) lane].push_back(i);
        clips[(size_t) i].lane = lane;
    }
}

inline int laneCountOf(const Track& track)
{
    int n = std::max(1, track.minLanes);
    for (const auto& c : track.clips) n = std::max(n, c.lane + 1);
    return n;
}

// The lane a new take goes to: the first lane without clips (e.g. one added by hand), else a new one below.
inline int newTakeLane(const Track& track)
{
    const int n = laneCountOf(track);
    for (int l = 0; l < n; ++l)
    {
        bool used = false;
        for (const auto& c : track.clips) used = used || c.lane == l;
        if (!used) return l;
    }
    return n;
}

// ---- Drum pad order: only the display order of the 16 pads (the sounds and MIDI notes stay as they are).
inline int drumPadAtSlot(const Track& t, int slot)
{
    return t.drumOrder.size() == 16 ? t.drumOrder[(size_t) slot] : slot;
}
inline int drumSlotOfPad(const Track& t, int pad)
{
    if (t.drumOrder.size() == 16)
        for (int k = 0; k < 16; ++k)
            if (t.drumOrder[(size_t) k] == pad)
                return k;
    return pad;
}
// Moves the pad on row `from` to row `to` (the rows in between shift by one).
inline bool moveDrumSlot(Track& t, int from, int to)
{
    if (from < 0 || from > 15 || to < 0 || to > 15 || from == to)
        return false;
    if (t.drumOrder.size() != 16)
    {
        t.drumOrder.resize(16);
        for (int k = 0; k < 16; ++k) t.drumOrder[(size_t) k] = k;
    }
    const int pad = t.drumOrder[(size_t) from];
    t.drumOrder.erase(t.drumOrder.begin() + from);
    t.drumOrder.insert(t.drumOrder.begin() + to, pad);
    return true;
}

// The major or minor key that holds the most note time of a track (tonic weight breaks ties).
// Returns false when the track has no notes.
inline bool detectTrackKey(const Track& track, int& tonicOut, bool& minorOut)
{
    double weight[12] = {};
    double total = 0.0;
    for (const auto& c : track.clips)
        for (const auto& n : c.notes)
        {
            const double w = n.length > 0.1 ? n.length : 0.1;
            weight[Music::pitchClass(n.pitch)] += w;
            total += w;
        }
    if (total <= 0.0)
        return false;

    Music::detectKey(weight, tonicOut, minorOut);
    return true;
}

// A named position on the timeline (a section starts here and lasts until the next marker). Kept sorted by beat.
constexpr int maxMarkers = 64;

struct Marker
{
    double beat = 0.0;
    std::string name;
};

// A named part of the song (A, B, C ...): a rectangle over the timeline, from `start` to `end` (beats) and from `firstTrack` to `lastTrack`.
struct Section
{
    std::string name;
    double start = 0.0, end = 0.0;
    int firstTrack = 0, lastTrack = 0;
    bool collapsed = false;   // shown as one block instead of its clips (they still play)
};
constexpr int maxSections = 64;

struct Song
{
    // Not saved. The last "Paste sound" onto a whole track: undo / redo across it loads that track's plugins again.
    int pasteSerial = 0;   // rises with every such paste (0 = none)
    int pasteTrack = -1;

    double bpm = 120.0;
    int timeSigNum = 4, timeSigDen = 4;   // time signature (e.g. 3/4, 6/8); bar lines, snapping and clip lengths follow it
    // Length of one bar in beats (quarter notes): 4/4 = 4, 3/4 = 3, 6/8 = 3, 7/8 = 3.5.
    double barBeats() const { return timeSigNum * 4.0 / timeSigDen; }
    float masterVolume = 1.0f;   // final output level, 0 .. 1
    int keyLock = 0;             // the project's key: 0 .. 11 major (C = 0), 12 .. 23 minor, -1 = off; a new project is in C major
    std::vector<Track> tracks = std::vector<Track>(1);
    std::vector<Marker> markers;
    std::vector<Section> sections;
};

// Where the sound of a note that ends at `noteEnd` (inside clip `clip` of `track`) has faded out, in beats. Equals noteEnd for sounds without
// a release (drums, piano, plugins). It follows the track's envelope, but when the clip ends without another one carrying on, the fade is
// shortened to clipEndReleaseSeconds after the clip's end (see Scheduler.h). Used to draw the release tails.
inline double noteTailEnd(const Song& song, int track, int clip, double noteEnd)
{
    const auto& tr = song.tracks[(size_t) track];
    if (!instrumentHasEnvelope(tr.instrument))
        return noteEnd;
    const Env e = tr.env.custom ? tr.env : instrumentDefaultEnv(tr.instrument, tr.resonance);
    const double beatsPerSecond = song.bpm / 60.0;
    double tailEnd = noteEnd + (double) e.release * beatsPerSecond;
    const auto& c = tr.clips[(size_t) clip];
    const double clipEnd = c.start + c.length;
    bool carriesOn = false;
    for (int j = 0; j < (int) tr.clips.size() && !carriesOn; ++j)
        if (j != clip && tr.clips[(size_t) j].start <= clipEnd + 1.0e-6 && tr.clips[(size_t) j].start + tr.clips[(size_t) j].length > clipEnd + 1.0e-6)
            carriesOn = true;
    if (!carriesOn)
        tailEnd = std::min(tailEnd, std::max(noteEnd, clipEnd + (double) engine::clipEndReleaseSeconds * beatsPerSecond));
    return tailEnd;
}
