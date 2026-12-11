#include "ToneEngine.h"

namespace
{
    double polyBlep(double t, double dt)
    {
        if (t < dt)       { t /= dt; return t + t - t * t - 1.0; }
        if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
        return 0.0;
    }

    double sawOf(double phase, double inc)  { return 2.0 * phase - 1.0 - polyBlep(phase, inc); }
    double wrap(double p)                    { return p - std::floor(p); }

    constexpr double twoPi = 6.283185307179586;
}

ToneEngine::ToneEngine()
{
    for (int i = 0; i < 8; ++i)
        synth.addVoice(new ToneVoice(*this));
    synth.addSound(new SubtractiveSound());
}

void ToneVoice::setCurrentPlaybackSampleRate(double newRate)
{
    juce::SynthesiserVoice::setCurrentPlaybackSampleRate(newRate);
    adsr.setSampleRate(newRate);
    filter.prepare({ newRate, 512, 1 });
    filter.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
}

void ToneVoice::updateIncrement()
{
    inc = baseFreq * std::pow(2.0, bend / 12.0) / getSampleRate();
}

void ToneVoice::startNote(int midiNote, float velocity, juce::SynthesiserSound*, int pitchWheel)
{
    kind = engine.getKind();
    const auto* p = engine.getParams();
    const float tone = p != nullptr ? p->cutoff.load() : 0.5f;
    decay = p != nullptr ? p->resonance.load() : 0.5f;

    baseFreq = juce::MidiMessage::getMidiNoteInHertz(midiNote);
    bend = (pitchWheel - 8192) / 8192.0 * 2.0;
    level = velocity;
    age = 0.0;
    for (auto& x : ph) x = 0.0;
    filter.reset();
    lastOut = 0.0f;
    updateIncrement();
    (void) tone;

    switch (kind)
    {
        case Instrument::bass:    adsr.setParameters({ 0.003f, 0.12f + 0.5f * decay, 0.55f, 0.10f }); break;
        case Instrument::organ:   adsr.setParameters({ 0.008f, 0.0f, 1.0f, 0.07f }); break;
        case Instrument::pluck:   adsr.setParameters({ 0.001f, 0.0f, 1.0f, 0.12f }); break;
        case Instrument::strings: adsr.setParameters({ 0.30f, 0.2f, 0.85f, 0.5f + 0.8f * decay }); break;
        case Instrument::bell:    adsr.setParameters({ 0.001f, 0.8f + 3.0f * decay, 0.0f, 0.4f }); break;
        case Instrument::lead:    adsr.setParameters({ 0.01f, 0.15f, 0.7f, 0.12f }); break;
        case Instrument::subBass: adsr.setParameters({ 0.005f, 0.2f, 0.85f, 0.10f }); break;
        case Instrument::acidBass:adsr.setParameters({ 0.002f, 0.15f + 0.4f * decay, 0.5f, 0.08f }); break;
        case Instrument::brass:   adsr.setParameters({ 0.05f, 0.1f, 0.85f, 0.15f }); break;
        case Instrument::sawLead: adsr.setParameters({ 0.005f, 0.1f, 0.8f, 0.15f }); break;
        case Instrument::chip:    adsr.setParameters({ 0.002f, 0.05f + 0.2f * decay, 0.7f, 0.05f }); break;
        case Instrument::warmPad: adsr.setParameters({ 0.6f, 0.3f, 0.85f, 0.8f + 1.2f * decay }); break;
        case Instrument::vibes:   adsr.setParameters({ 0.001f, 1.5f + 3.0f * decay, 0.0f, 0.5f }); break;
        case Instrument::marimba: adsr.setParameters({ 0.001f, 0.3f + 1.0f * decay, 0.0f, 0.2f }); break;
        case Instrument::kalimba: adsr.setParameters({ 0.001f, 0.4f + 1.2f * decay, 0.0f, 0.25f }); break;
        case Instrument::harp:    adsr.setParameters({ 0.001f, 0.0f, 1.0f, 0.2f }); break;
        case Instrument::flute:   adsr.setParameters({ 0.08f, 0.1f, 0.9f, 0.15f }); break;
        default:                  adsr.setParameters({ 0.005f, 0.25f, 0.6f, 0.25f }); break;
    }

    if (kind == Instrument::pluck || kind == Instrument::harp)
    {
        const double f = juce::jmax(40.0, baseFreq);
        lineLen = juce::jlimit(2, maxDelay - 1, (int) std::round(getSampleRate() / f));
        for (int i = 0; i < lineLen; ++i)
            line[(size_t) i] = rng.nextFloat() * 2.0f - 1.0f;   // the noise burst that is the "pick"
        linePos = 0;
        damp = (kind == Instrument::harp ? 0.990f : 0.980f) + (kind == Instrument::harp ? 0.0095f : 0.0195f) * decay;   // closer to 1 = rings longer
    }
    adsr.noteOn();
}

void ToneVoice::stopNote(float, bool allowTailOff)
{
    if (allowTailOff)
        adsr.noteOff();
    else
    {
        adsr.reset();
        clearCurrentNote();
    }
}

void ToneVoice::pitchWheelMoved(int newValue)
{
    bend = (newValue - 8192) / 8192.0 * 2.0;
    updateIncrement();
}

float ToneVoice::nextSample(float tone)
{
    const double sr = getSampleRate();
    switch (kind)
    {
        case Instrument::bass:
        {
            const double saw = sawOf(ph[0], inc);
            const double sub = std::sin(twoPi * ph[1]);
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * 0.5);
            return (float) (0.7 * saw + 0.8 * sub);
        }
        case Instrument::organ:
        {
            // Drawbars: 16', 8', 4', 2 2/3', 2' - the tone control opens the upper ones.
            static const double ratio[5] = { 0.5, 1.0, 2.0, 3.0, 4.0 };
            static const double amp[5]   = { 0.7, 1.0, 0.6, 0.4, 0.3 };
            double s = 0.0;
            for (int h = 0; h < 5; ++h)
            {
                const double gain = h < 2 ? 1.0 : (0.15 + 0.85 * tone);
                s += amp[h] * gain * std::sin(twoPi * ph[h]);
                ph[h] = wrap(ph[h] + inc * ratio[h]);
            }
            return (float) (s * 0.35);
        }
        case Instrument::pluck:
        case Instrument::harp:
        {
            const float cur = line[(size_t) linePos];
            const int next = (linePos + 1) % lineLen;
            line[(size_t) linePos] = damp * 0.5f * (cur + line[(size_t) next]);
            linePos = next;
            return cur;
        }
        case Instrument::strings:
        {
            double s = 0.0;
            static const double detune[3] = { 0.992, 1.0, 1.008 };
            for (int k = 0; k < 3; ++k)
            {
                const double i = inc * detune[k];
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            return (float) (s * 0.33);
        }
        case Instrument::bell:
        {
            // Two FM operators with inharmonic ratios; the modulation fades so the sound turns pure.
            const double idx = (1.5 + 4.0 * tone) * std::exp(-age * (1.2 + 1.5 * (1.0 - decay)));
            const double mod = std::sin(twoPi * ph[1]);
            const double mod2 = std::sin(twoPi * ph[2]);
            const double s = std::sin(twoPi * ph[0] + idx * mod) + 0.35 * std::sin(twoPi * ph[3] + 0.6 * idx * mod2);
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * 3.5);
            ph[2] = wrap(ph[2] + inc * 5.4);
            ph[3] = wrap(ph[3] + inc * 2.76);
            return (float) (s * 0.5);
        }
        case Instrument::lead:
        {
            const double vib = 1.0 + 0.004 * std::sin(twoPi * 5.2 * age) * juce::jmin(1.0, age * 3.0);
            const double i = inc * vib;
            const double duty = 0.5 + 0.18 * std::sin(twoPi * 0.7 * age);
            const double pulse = sawOf(ph[0], i) - sawOf(wrap(ph[0] + duty), i);
            ph[0] = wrap(ph[0] + i);
            return (float) (pulse * 0.6);
        }
        case Instrument::subBass:
        {
            const double s = std::sin(twoPi * ph[0]) + 0.25 * std::sin(twoPi * ph[1]);
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * 2.0);
            return (float) (s * 0.9);
        }
        case Instrument::acidBass:
        {
            const double s = sawOf(ph[0], inc);
            ph[0] = wrap(ph[0] + inc);
            return (float) s;
        }
        case Instrument::brass:
        {
            double s = 0.0;
            static const double detune[2] = { 0.997, 1.003 };
            for (int k = 0; k < 2; ++k)
            {
                const double i = inc * detune[k];
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            return (float) (s * 0.5);
        }
        case Instrument::sawLead:
        {
            const double vib = 1.0 + 0.003 * std::sin(twoPi * 5.5 * age) * juce::jmin(1.0, age * 2.0);
            double s = 0.0;
            static const double detune[2] = { 0.994, 1.006 };
            for (int k = 0; k < 2; ++k)
            {
                const double i = inc * detune[k] * vib;
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            return (float) (s * 0.5);
        }
        case Instrument::chip:
        {
            const double pulse = sawOf(ph[0], inc) - sawOf(wrap(ph[0] + 0.25), inc);   // 25 % pulse
            ph[0] = wrap(ph[0] + inc);
            return (float) (pulse * 0.6);
        }
        case Instrument::warmPad:
        {
            double s = 0.0;
            static const double detune[4] = { 0.990, 0.997, 1.003, 1.010 };
            for (int k = 0; k < 4; ++k)
            {
                const double i = inc * detune[k];
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            return (float) (s * 0.25);
        }
        case Instrument::vibes:
        case Instrument::marimba:
        case Instrument::kalimba:
        {
            // Mallet family: FM with a harmonic modulator; the modulation dies fast so only the soft tone remains.
            const double ratio = kind == Instrument::vibes ? 4.0 : kind == Instrument::marimba ? 3.0 : 5.0;
            const double fade = kind == Instrument::vibes ? 1.2 : kind == Instrument::marimba ? 9.0 : 5.0;
            const double idx = (0.6 + 2.5 * tone) * std::exp(-age * fade);
            const double s = std::sin(twoPi * ph[0] + idx * std::sin(twoPi * ph[1]));
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * ratio);
            const double trem = kind == Instrument::vibes ? 0.8 + 0.2 * std::sin(twoPi * 5.0 * age) : 1.0;   // vibraphone motor
            return (float) (s * trem * 0.6);
        }
        case Instrument::flute:
        {
            const double vib = 1.0 + 0.004 * std::sin(twoPi * 5.0 * age) * juce::jmin(1.0, age * 1.5);
            const double s = std::sin(twoPi * ph[0]) + 0.2 * std::sin(twoPi * ph[1]);
            ph[0] = wrap(ph[0] + inc * vib);
            ph[1] = wrap(ph[1] + inc * vib * 2.0);
            const double breath = (rng.nextFloat() * 2.0f - 1.0f) * (0.03 + 0.05 * tone);
            return (float) (s * 0.7 + breath);
        }
        default:
            break;
    }
    (void) sr;
    return 0.0f;
}

void ToneVoice::renderNextBlock(juce::AudioBuffer<float>& out, int start, int num)
{
    if (!adsr.isActive())
        return;

    const auto* p = engine.getParams();
    const float tone = p != nullptr ? p->cutoff.load() : 0.5f;
    const int channels = out.getNumChannels();

    // The tone control is a low-pass cutoff (not for the pluck/organ/bell, which shape their own tone).
    const bool filtered = kind == Instrument::bass || kind == Instrument::strings || kind == Instrument::lead
                       || kind == Instrument::acidBass || kind == Instrument::brass || kind == Instrument::sawLead
                       || kind == Instrument::warmPad || kind == Instrument::chip;
    if (filtered)
    {
        const bool lowKind = kind == Instrument::bass || kind == Instrument::acidBass;
        const float base = lowKind ? 120.0f : 300.0f;
        float cutoff = base * std::pow(60.0f, tone);
        float q = 0.7f + 0.5f * tone;
        if (kind == Instrument::acidBass)
        {
            cutoff *= 0.4f + 4.0f * (float) std::exp(-age * (5.0 + 6.0 * (1.0 - decay)));   // the "wow" sweep
            q = 2.5f + 3.0f * tone;
        }
        else if (kind == Instrument::brass)
            cutoff *= 0.25f + 0.75f * (1.0f - (float) std::exp(-age * 9.0));               // opens up after the attack
        else if (kind == Instrument::warmPad)
            cutoff = juce::jmin(cutoff, 3500.0f);
        filter.setCutoffFrequency(juce::jlimit(40.0f, 18000.0f, cutoff));
        filter.setResonance(q);
    }

    for (int i = 0; i < num; ++i)
    {
        float s = nextSample(tone);
        if (filtered)
            s = filter.processSample(0, s);
        else if (kind == Instrument::pluck || kind == Instrument::harp)
        {
            // simple one-pole tone shaping on top of the string
            lastOut += (0.15f + 0.85f * tone) * (s - lastOut);
            s = lastOut;
        }
        s *= adsr.getNextSample() * level * 0.35f;

        for (int c = 0; c < channels; ++c)
            out.addSample(c, start + i, s);

        age += 1.0 / getSampleRate();
        if (!adsr.isActive())
        {
            clearCurrentNote();
            break;
        }
    }
}
