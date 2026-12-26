#pragma once

#include <array>
#include <atomic>
#include <vector>
#include "Adsr.h"
#include "Audio.h"
#include "LayeredVoice.h"
#include "MidiEvent.h"
#include "Rng.h"
#include "SynthParams.h"
#include "TptFilter.h"
#include "VoicePool.h"
#include "Song.h"

namespace engine
{
class ToneEngine;

// One voice for all of the extra built-in instruments (bass, organ, pluck, strings, bell, lead).
// Which sound it makes depends on the engine's current instrument. The track's two shared
// parameters are used as: cutoff = tone (brightness), resonance = decay / length.
class ToneVoice : public VoiceBase
{
public:
    explicit ToneVoice(const ToneEngine& owner) : engine(owner) {}

    void prepare(double newRate);
    void startNote(int midiNote, float velocity, int pitchWheel);
    void stopNote(bool allowTailOff);
    void capRelease(float seconds) { adsr.capRelease(seconds); }
    void pitchWheelMoved(int newValue);
    void renderNextBlock(AudioView&, int startSample, int numSamples);
    void setPitchRatio(double r) { if (r != pitchRatio) { pitchRatio = r; updateIncrement(); } }

private:
    float nextSample(float tone);
    float extra(int k) const;   // setting k of the instrument (InstrumentExtras.h)
    float shaped(float s);      // noise and steam: the settings applied to the raw noise
    void updateIncrement();

    const ToneEngine& engine;
    Instrument kind = Instrument::bass;
    TptFilter filter;
    Adsr adsr;
    double baseFreq = 440.0, bend = 0.0, inc = 0.0;
    double ph[6] {};            // oscillator phases
    double age = 0.0;           // seconds since the note started
    double pitchRatio = 1.0;
    float level = 0.0f, decay = 0.5f;

    // Karplus-Strong string for the pluck: a short delay line with a damping average.
    static constexpr int maxDelay = 4096;
    std::array<float, maxDelay> line {};
    int lineLen = 100, linePos = 0;
    float damp = 0.996f;
    Rng rng;
    float lastOut = 0.0f;
    double pk[3] {};            // pink noise filter state
    double brown = 0.0;         // brown noise integrator
    double lfo = 0.0;           // cycles of the slow movement (gusts, waves, pulses, wobble), so a new speed does not jump
    TptFilter band;             // noise: the "Focus" band
    float gust = 0.0f, gustFrom = 0.0f, gustTo = 0.0f, held = 0.0f;   // noise: "Random" volume (dB) and "Grain" hold
    int gustLeft = 0, gustPos = 0, holdLeft = 0;
};

class ToneEngine
{
public:
    ToneEngine();

    void setParams(const SynthParams* p) { params = p; }
    const SynthParams* getParams() const { return params; }
    void setKind(Instrument i) { kind = (int) i; }
    Instrument getKind() const { return (Instrument) kind.load(); }

    void prepare(double sampleRate) { pool.setSampleRate(sampleRate); }
    void render(AudioView& buffer, const std::vector<MidiEvent>& midi, int startSample, int numSamples)
    {
        pool.render(buffer, midi, startSample, numSamples);
    }
    void allNotesOff() { pool.allNotesOff(0, true); }
    void hardOff() { pool.allNotesOff(0, false); }   // cut everything at once (no release tail)

private:
    const SynthParams* params = nullptr;
    std::atomic<int> kind { (int) Instrument::bass };
    VoicePool<LayeredVoice<ToneVoice>> pool;
};

inline const SynthParams* patchParams(const ToneEngine& e) { return e.getParams(); }
}
