#pragma once

#include "Audio.h"
#include "MidiEvent.h"
#include "SynthParams.h"
#include "VoicePool.h"

namespace engine
{
class PianoEngine;

// Simple FM electric piano: a sine carrier with a decaying modulator (the "tine" bark), a bright
// bell-like attack transient, and a decay that is longer for low notes.
class PianoVoice : public VoiceBase
{
public:
    explicit PianoVoice(const PianoEngine& owner) : engine(owner) {}

    void prepare(double newRate) { setSampleRate(newRate); }
    void startNote(int midiNote, float velocity, int pitchWheel);
    void stopNote(bool allowTailOff);
    void pitchWheelMoved(int newValue);
    void renderNextBlock(AudioView&, int startSample, int numSamples);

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
    void prepare(double sampleRate) { pool.setSampleRate(sampleRate); }
    void render(AudioView& buffer, const std::vector<MidiEvent>& midi, int startSample, int numSamples)
    {
        pool.render(buffer, midi, startSample, numSamples);
    }
    void allNotesOff() { pool.allNotesOff(0, true); }
    void hardOff() { pool.allNotesOff(0, false); }   // cut everything at once (no release tail)

private:
    const SynthParams* params = nullptr;
    VoicePool<PianoVoice> pool;
};
}
