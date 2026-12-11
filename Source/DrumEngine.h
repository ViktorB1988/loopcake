#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "DrumKit.h"
#include "SynthEngine.h"

// Synthesised drum machine (no samples): 16 pads, one-shot voices, closed hat chokes open hat.
// Uses the track's shared parameters: cutoff = tone (low-pass), resonance = decay length.
class DrumEngine
{
public:
    void setParams(const SynthParams* p) { params = p; }
    void prepare(double sr) { sampleRate = sr; }
    void render(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, int startSample, int numSamples);
    void allNotesOff();

private:
    struct Voice
    {
        bool active = false;
        int type = 0;
        float vel = 0.0f;
        double age = 0.0;       // samples since trigger
        double phase = 0.0, phase2 = 0.0;
        float lp = 0.0f;        // filter state for noise high-pass
        juce::uint64 order = 0;
    };

    void trigger(int pitch, float velocity);
    float tick(Voice&, float decay);
    float noise()
    {
        rng = rng * 1664525u + 1013904223u;
        return (float) ((rng >> 8) & 0xFFFF) / 32768.0f - 1.0f;
    }

    static constexpr int numVoices = 24;
    Voice voices[numVoices];
    const SynthParams* params = nullptr;
    double sampleRate = 44100.0;
    juce::uint32 rng = 12345u;
    juce::uint64 counter = 0;
    float toneState = 0.0f;
};
