#pragma once

#include <cmath>
#include "Song.h"

// The settings only some instruments have (a "Sound" knob each, 0..1). What a knob means depends on the instrument;
// at its standard value the instrument sounds as designed.
namespace engine::extras
{
    struct Spec
    {
        const char* name;
        float standard;
        float (*hz)(float) = nullptr;   // for a frequency or speed: what the value stands for
    };

    inline float noiseHz(float v)  { return 60.0f * std::pow(250.0f, v); }          // 60 Hz .. 15 kHz
    inline float gustHz(float v)   { return 0.17f * std::pow(8.0f, 2.0f * v - 1.0f); }
    inline float waveHz(float v)   { return 0.12f * std::pow(6.0f, 2.0f * v - 1.0f); }
    inline float pulseHz(float v)  { return 0.5f * std::pow(24.0f, v); }
    inline float wobbleHz(float v) { return 2.5f * std::pow(4.0f, 2.0f * v - 1.0f); }

    // Fills `out` with the instrument's settings and returns how many there are (0 .. numSoundExtras).
    inline int of(Instrument i, Spec (&out)[numSoundExtras])
    {
        auto set = [&out](std::initializer_list<Spec> list)
        {
            int n = 0;
            for (const auto& s : list)
                out[n++] = s;
            return n;
        };
        switch (i)
        {
            case Instrument::whiteNoise:
            case Instrument::pinkNoise:
            case Instrument::brownNoise: return set({ { "Freq", 0.5f, noiseHz }, { "Focus", 0.0f }, { "Random", 0.0f }, { "Grain", 0.0f }, { "Smooth", 0.5f } });
            case Instrument::wind:       return set({ { "Speed", 0.5f, gustHz }, { "Gusts", 0.5f }, { "Whistle", 0.5f }, { "Random", 0.0f } });
            case Instrument::waves:      return set({ { "Speed", 0.5f, waveHz }, { "Depth", 0.85f } });
            case Instrument::steam:      return set({ { "Speed", 0.3f, pulseHz }, { "Pulse", 0.0f }, { "Random", 0.0f }, { "Grain", 0.0f } });
            case Instrument::crackle:    return set({ { "Density", 0.5f }, { "Length", 0.5f } });
            case Instrument::wobbleBass: return set({ { "Speed", 0.5f, wobbleHz }, { "Depth", 1.0f } });
            default: return 0;
        }
    }

    // The value a track plays setting k of its instrument with (its own one, else the standard).
    inline float value(const Track& t, int k)
    {
        Spec specs[numSoundExtras] {};
        if (k >= of(t.instrument, specs))
            return 0.0f;
        const float own = t.patch.extraFor == (int) t.instrument ? t.patch.extra[k] : -1.0f;
        return own >= 0.0f ? own : specs[k].standard;
    }

    inline void set(Track& t, int k, float v)
    {
        if (t.patch.extraFor != (int) t.instrument)   // those of another instrument mean something else
        {
            for (auto& x : t.patch.extra)
                x = -1.0f;
            t.patch.extraFor = (int) t.instrument;
        }
        t.patch.extra[k] = v;
    }
}
