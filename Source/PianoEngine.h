#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "SynthEngine.h"

class PianoEngine;

// Simple FM electric piano: a sine carrier with a decaying modulator (the "tine" bark), a bright
// bell-like attack transient, and a decay that is longer for low notes.
class PianoVoice : public juce::SynthesiserVoice
{
public:
    explicit PianoVoice(const PianoEngine& owner) : engine(owner) {}

    bool canPlaySound(juce::SynthesiserSound* s) override { return dynamic_cast<SubtractiveSound*>(s) != nullptr; }
    void startNote(int midiNote, float velocity, juce::SynthesiserSound*, int pitchWheel) override;
    void stopNote(float velocity, bool allowTailOff) override;
    void pitchWheelMoved(int newValue) override;
    void controllerMoved(int, int) override {}
    void renderNextBlock(juce::AudioBuffer<float>&, int startSample, int numSamples) override;

private:
    void updateIncrement();

    const PianoEngine& engine;
    double phase = 0.0, tinePhase = 0.0, increment = 0.0;
    double baseFreq = 440.0, bendSemitones = 0.0;
    double age = 0.0, releaseAge = 0.0;   // seconds
    float velocity = 0.0f, tau = 1.0f, brightness = 1.0f;
    bool released = false;
};

// Uses the track's shared parameters: cutoff = tone (brightness), resonance = decay length.
class PianoEngine
{
public:
    PianoEngine();

    void setParams(const SynthParams* p) { params = p; }
    const SynthParams* getParams() const { return params; }
    void prepare(double sampleRate) { synth.setCurrentPlaybackSampleRate(sampleRate); }
    void render(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, int startSample, int numSamples)
    {
        synth.renderNextBlock(buffer, midi, startSample, numSamples);
    }
    void allNotesOff() { synth.allNotesOff(0, true); }
    void hardOff() { synth.allNotesOff(0, false); }   // cut everything at once (no release tail)

private:
    const SynthParams* params = nullptr;
    juce::Synthesiser synth;
};
