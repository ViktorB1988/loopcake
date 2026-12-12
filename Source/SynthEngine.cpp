#include "SynthEngine.h"

SubtractiveVoice::SubtractiveVoice(const SynthParams& p) : params(p)
{
    adsr.setParameters({ 0.005f, 0.25f, 0.6f, 0.25f });
    filter.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
}

void SubtractiveVoice::setCurrentPlaybackSampleRate(double newRate)
{
    juce::SynthesiserVoice::setCurrentPlaybackSampleRate(newRate);
    adsr.setSampleRate(newRate);
    filter.prepare({ newRate, 512, 1 });
}

void SubtractiveVoice::updateIncrement()
{
    const double freq = baseFreq * std::pow(2.0, bendSemitones / 12.0);
    increment = freq / getSampleRate();
}

void SubtractiveVoice::startNote(int midiNote, float velocity, juce::SynthesiserSound*, int pitchWheel)
{
    baseFreq = juce::MidiMessage::getMidiNoteInHertz(midiNote);
    bendSemitones = (pitchWheel - 8192) / 8192.0 * 2.0;
    level = velocity;
    phase = 0.0;
    filter.reset();
    updateIncrement();
    if (params.envCustom.load())
        adsr.setParameters({ params.envA.load(), params.envD.load(), params.envS.load(), params.envR.load() });
    else
        adsr.setParameters({ 0.005f, 0.25f, 0.6f, 0.25f });
    adsr.noteOn();
}

void SubtractiveVoice::stopNote(float, bool allowTailOff)
{
    if (allowTailOff)
    {
        adsr.noteOff();
    }
    else
    {
        adsr.reset();
        clearCurrentNote();
    }
}

void SubtractiveVoice::pitchWheelMoved(int newValue)
{
    bendSemitones = (newValue - 8192) / 8192.0 * 2.0;
    updateIncrement();
}

static double polyBlep(double t, double dt)
{
    if (t < dt)       { t /= dt; return t + t - t * t - 1.0; }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
    return 0.0;
}

void SubtractiveVoice::renderNextBlock(juce::AudioBuffer<float>& out, int start, int num)
{
    if (!adsr.isActive())
        return;

    const int channels = out.getNumChannels();

    // Cutoff 40 Hz..18 kHz (exponential), resonance Q 0.7..9.7; updated once per block.
    const float cut = params.cutoff.load();
    const float res = params.resonance.load();
    filter.setCutoffFrequency(40.0f * std::pow(450.0f, cut));
    filter.setResonance(0.7f + res * res * 9.0f);

    for (int i = 0; i < num; ++i)
    {
        const double saw = 2.0 * phase - 1.0 - polyBlep(phase, increment);
        const float env = adsr.getNextSample();
        const float s = filter.processSample(0, (float) saw) * env * level * 0.25f;

        for (int c = 0; c < channels; ++c)
            out.addSample(c, start + i, s);

        phase += increment;
        if (phase >= 1.0)
            phase -= 1.0;

        if (!adsr.isActive())
        {
            clearCurrentNote();
            break;
        }
    }
}

SynthEngine::SynthEngine()
{
    for (int i = 0; i < 16; ++i)
        synth.addVoice(new SubtractiveVoice(params));
    synth.addSound(new SubtractiveSound());
}

void SynthEngine::prepare(double sampleRate)
{
    synth.setCurrentPlaybackSampleRate(sampleRate);
}

void SynthEngine::render(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, int startSample, int numSamples)
{
    synth.renderNextBlock(buffer, midi, startSample, numSamples);
}
