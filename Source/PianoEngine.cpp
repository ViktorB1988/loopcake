#include "PianoEngine.h"

PianoEngine::PianoEngine()
{
    for (int i = 0; i < 16; ++i)
        synth.addVoice(new PianoVoice(*this));
    synth.addSound(new SubtractiveSound());
}

void PianoVoice::updateIncrement()
{
    increment = baseFreq * std::pow(2.0, bendSemitones / 12.0) / getSampleRate();
}

void PianoVoice::startNote(int midiNote, float vel, juce::SynthesiserSound*, int pitchWheel)
{
    const auto* p = engine.getParams();
    const float tone = p != nullptr ? p->cutoff.load() : 0.5f;
    const float decay = p != nullptr ? p->resonance.load() : 0.5f;

    baseFreq = juce::MidiMessage::getMidiNoteInHertz(midiNote);
    bendSemitones = (pitchWheel - 8192) / 8192.0 * 2.0;
    velocity = vel;
    brightness = 0.3f + 1.7f * tone;                                       // tone 0..1 -> 0.3..2.0
    tau = (0.5f + 2.2f * (1.0f - (float) midiNote / 127.0f)) * (0.5f + decay);   // low notes ring longer
    phase = tinePhase = 0.0;
    age = releaseAge = 0.0;
    released = false;
    updateIncrement();
}

void PianoVoice::stopNote(float, bool allowTailOff)
{
    if (allowTailOff)
        released = true;
    else
        clearCurrentNote();
}

void PianoVoice::pitchWheelMoved(int newValue)
{
    bendSemitones = (newValue - 8192) / 8192.0 * 2.0;
    updateIncrement();
}

void PianoVoice::renderNextBlock(juce::AudioBuffer<float>& out, int start, int num)
{
    if (!isVoiceActive())
        return;

    const double sr = getSampleRate();
    const double dt = 1.0 / sr;
    const int channels = out.getNumChannels();
    const bool tineFits = baseFreq * 14.0 < 0.45 * sr;
    const double twoPi = juce::MathConstants<double>::twoPi;

    for (int i = 0; i < num; ++i)
    {
        const float t = (float) age;
        const float attack = juce::jmin(1.0f, t / 0.004f);
        const float decayEnv = 0.7f * std::exp(-t / tau) + 0.3f * std::exp(-t / (tau * 4.0f));
        const float rel = released ? std::exp((float) -releaseAge / 0.12f) : 1.0f;

        const float index = brightness * (0.4f + 1.6f * velocity) * std::exp(-t / 0.4f);
        float s = (float) std::sin(twoPi * phase + index * std::sin(twoPi * phase));
        if (tineFits)
            s += 0.15f * velocity * (float) std::sin(twoPi * tinePhase) * std::exp(-t / 0.04f);

        const float v = s * attack * decayEnv * rel * velocity * 0.35f;
        for (int c = 0; c < channels; ++c)
            out.addSample(c, start + i, v);

        phase += increment;
        if (phase >= 1.0) phase -= 1.0;
        tinePhase += increment * 14.0;
        if (tinePhase >= 1.0) tinePhase -= std::floor(tinePhase);

        age += dt;
        if (released)
            releaseAge += dt;

        if ((released && rel < 0.001f) || decayEnv < 0.0004f)
        {
            clearCurrentNote();
            break;
        }
    }
}
