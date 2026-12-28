#pragma once

#include <cstdint>
#include <vector>
#include "Audio.h"
#include "MidiEvent.h"
#include "SynthParams.h"
#include "DrumKit.h"

// Synthesised drum machine (no samples): 16 pads, one-shot voices, closed hat chokes open hat.
// Uses the track's shared parameters: cutoff = tone (low-pass), resonance = decay length.
namespace engine
{
class DrumEngine
{
public:
    void setParams(const SynthParams* p) { params = p; }
    void prepare(double sr) { sampleRate = sr; }
    void render(AudioView& buffer, const std::vector<MidiEvent>& midi, int startSample, int numSamples);
    void allNotesOff();   // soft: the voices fade out within a few ms
    void hardOff();       // cut at once

private:
    struct Voice
    {
        bool active = false;
        int type = 0;
        float vel = 0.0f;
        double age = 0.0;       // samples since trigger
        double phase = 0.0, phase2 = 0.0;
        bool dying = false;     // retriggered: fades out quickly instead of being cut (a cut makes a click)
        float fade = 1.0f;
        float lp = 0.0f;        // filter state for noise high-pass
        float soft = 0.0f;      // filter state for "bright"
        float ratio = 1.0f;     // pitch, from the tune
        DrumSound sound;        // how its pad sounded when it was hit
        std::uint64_t order = 0;
    };

    void trigger(int pitch, float velocity, std::uint64_t tone);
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
    std::uint32_t rng = 12345u;
    std::uint64_t counter = 0;
    float toneState = 0.0f;
};
}
