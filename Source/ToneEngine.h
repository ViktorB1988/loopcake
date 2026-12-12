#pragma once

#include <array>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "Song.h"
#include "SynthEngine.h"

class ToneEngine;

// One voice for all of the extra built-in instruments (bass, organ, pluck, strings, bell, lead).
// Which sound it makes depends on the engine's current instrument. The track's two shared
// parameters are used as: cutoff = tone (brightness), resonance = decay / length.
class ToneVoice : public juce::SynthesiserVoice
{
public:
    explicit ToneVoice(const ToneEngine& owner) : engine(owner) {}

    bool canPlaySound(juce::SynthesiserSound* s) override { return dynamic_cast<SubtractiveSound*>(s) != nullptr; }
    void startNote(int midiNote, float velocity, juce::SynthesiserSound*, int pitchWheel) override;
    void stopNote(float velocity, bool allowTailOff) override;
    void pitchWheelMoved(int newValue) override;
    void controllerMoved(int, int) override {}
    void setCurrentPlaybackSampleRate(double newRate) override;
    void renderNextBlock(juce::AudioBuffer<float>&, int startSample, int numSamples) override;

private:
    float nextSample(float tone);
    void updateIncrement();

    const ToneEngine& engine;
    Instrument kind = Instrument::bass;
    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::ADSR adsr;
    double baseFreq = 440.0, bend = 0.0, inc = 0.0;
    double ph[6] {};            // oscillator phases
    double age = 0.0;           // seconds since the note started
    float level = 0.0f, decay = 0.5f;

    // Karplus-Strong string for the pluck: a short delay line with a damping average.
    static constexpr int maxDelay = 4096;
    std::array<float, maxDelay> line {};
    int lineLen = 100, linePos = 0;
    float damp = 0.996f;
    juce::Random rng;
    float lastOut = 0.0f;
    double pk[3] {};            // pink noise filter state
    double brown = 0.0;         // brown noise integrator
};

class ToneEngine
{
public:
    ToneEngine();

    void setParams(const SynthParams* p) { params = p; }
    const SynthParams* getParams() const { return params; }
    void setKind(Instrument i) { kind = (int) i; }
    Instrument getKind() const { return (Instrument) kind.load(); }

    void prepare(double sampleRate) { synth.setCurrentPlaybackSampleRate(sampleRate); }
    void render(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, int startSample, int numSamples)
    {
        synth.renderNextBlock(buffer, midi, startSample, numSamples);
    }
    void allNotesOff() { synth.allNotesOff(0, true); }
    void hardOff() { synth.allNotesOff(0, false); }   // cut everything at once (no release tail)

private:
    const SynthParams* params = nullptr;
    std::atomic<int> kind { (int) Instrument::bass };
    juce::Synthesiser synth;
};
