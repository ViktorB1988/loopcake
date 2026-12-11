#pragma once

#include <juce_core/juce_core.h>
#include "Song.h"

// Names, defaults and value formatting for the built-in effects (shared by the UI and the DSP).
struct EffectInfo
{
    const char* name;
    const char* detail;
    const char* keywords;
    const char* params[3];
    float defaults[3];
};

inline const EffectInfo& effectInfo(EffectType t)
{
    static const EffectInfo infos[] = {
        { "None",       "",                       "",                                           { "", "", "" },                    { 0.0f, 0.0f, 0.0f } },
        { "Delay",      "Tempo-synced echo",      "delay echo repeat",                          { "Time", "Feedback", "Mix" },     { 0.5f, 0.35f, 0.3f } },
        { "Reverb",     "Room and hall space",    "reverb room hall space ambience",            { "Size", "Damping", "Mix" },      { 0.5f, 0.5f, 0.25f } },
        { "Chorus",     "Thickens and widens",    "chorus widen thicken detune",                { "Rate", "Depth", "Mix" },        { 0.25f, 0.4f, 0.4f } },
        { "Distortion", "Drive and grit",         "distortion overdrive drive saturation grit", { "Drive", "Tone", "Mix" },        { 0.3f, 0.7f, 0.6f } },
        { "Compressor", "Evens out dynamics",     "compressor dynamics punch level",            { "Threshold", "Ratio", "Makeup" }, { 0.5f, 0.3f, 0.2f } },
        { "Plugin",     "VST3 plugin",            "vst plugin",                                 { "", "", "" },                    { 0.0f, 0.0f, 0.0f } },
    };
    return infos[(int) t];
}

// Delay time steps in beats: 1/16, 1/8, dotted 1/8, 1/4, dotted 1/4, 1/2 note.
inline int delayIndex(float p)       { return juce::jmin(5, (int) (p * 6.0f)); }
inline double delayBeats(int index)  { static const double beats[] = { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 }; return beats[index]; }

inline juce::String effectParamText(EffectType t, int index, float v)
{
    const auto pct = juce::String(juce::roundToInt(v * 100.0f)) + "%";
    switch (t)
    {
        case EffectType::delay:
        {
            static const char* names[] = { "1/16", "1/8", "3/16", "1/4", "3/8", "1/2" };
            return index == 0 ? juce::String(names[delayIndex(v)]) : pct;
        }
        case EffectType::chorus:
            return index == 0 ? juce::String(0.1 + v * 4.0, 1) + " Hz" : pct;
        case EffectType::compressor:
            if (index == 0) return juce::String(juce::roundToInt(-40.0f + v * 40.0f)) + " dB";
            if (index == 1) return juce::String(1.0 + v * 11.0, 1) + ":1";
            return "+" + juce::String(v * 12.0, 1) + " dB";
        default:
            return pct;
    }
}
