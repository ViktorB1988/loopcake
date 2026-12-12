#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_dsp/juce_dsp.h>

// Basic subtractive voice: band-limited saw -> low-pass filter -> ADSR.
class SubtractiveSound : public juce::SynthesiserSound
{
public:
    bool appliesToNote(int) override    { return true; }
    bool appliesToChannel(int) override { return true; }
};

// Parameters shared between the UI/MIDI thread and the audio voices (normalised 0..1).
struct SynthParams
{
    std::atomic<float> cutoff { 0.65f };
    std::atomic<float> resonance { 0.1f };
    std::atomic<float> volume { 0.8f };   // track level
    std::atomic<float> pan { 0.0f };      // -1 left .. +1 right
    std::atomic<bool> mute { false };
    std::atomic<bool> envCustom { false };   // envelope override (see Env in Song.h)
    std::atomic<float> envA { 0.01f }, envD { 0.2f }, envS { 0.7f }, envR { 0.3f };
};

class SubtractiveVoice : public juce::SynthesiserVoice
{
public:
    explicit SubtractiveVoice(const SynthParams& p);

    bool canPlaySound(juce::SynthesiserSound* s) override { return dynamic_cast<SubtractiveSound*>(s) != nullptr; }
    void startNote(int midiNote, float velocity, juce::SynthesiserSound*, int pitchWheel) override;
    void stopNote(float velocity, bool allowTailOff) override;
    void pitchWheelMoved(int newValue) override;
    void controllerMoved(int, int) override {}
    void setCurrentPlaybackSampleRate(double newRate) override;
    void renderNextBlock(juce::AudioBuffer<float>&, int startSample, int numSamples) override;

private:
    void updateIncrement();

    const SynthParams& params;
    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::ADSR adsr;
    double phase = 0.0, increment = 0.0;
    double baseFreq = 440.0, bendSemitones = 0.0;
    float level = 0.0f;
};

// Owns the synthesiser and turns MIDI into audio. Called from the audio thread.
class SynthEngine
{
public:
    SynthEngine();

    SynthParams params;   // must be declared before the voices that reference it

    void prepare(double sampleRate);
    void render(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, int startSample, int numSamples);
    void allNotesOff() { synth.allNotesOff(0, true); }
    void hardOff() { synth.allNotesOff(0, false); }   // cut everything at once (no release tail)

private:
    juce::Synthesiser synth;
};
