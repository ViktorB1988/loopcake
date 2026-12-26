#include "ToneEngine.h"
#include "InstrumentExtras.h"
#include <algorithm>
#include <cmath>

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

    template <typename T> T jlimit(T lo, T hi, T v) { return v < lo ? lo : (hi < v ? hi : v); }

    constexpr double twoPi = 6.283185307179586;

    // A sound made of the first harmonics of one pitch (amp[0] = the fundamental). Harmonics that would pass the Nyquist limit are left out.
    double additive(double& phase, double inc, const double* amp, int n)
    {
        const double theta = twoPi * phase;
        double s = 0.0;
        for (int k = 1; k <= n && k * inc < 0.45; ++k)
            s += amp[k - 1] * std::sin(k * theta);
        phase = wrap(phase + inc);
        return s;
    }
}

Env instrumentDefaultEnv(Instrument kind, float decay)
{
    auto env = [](float a, float d, float s, float r) { Env e; e.attack = a; e.decay = d; e.sustain = s; e.release = r; return e; };
    switch (kind)
    {
        case Instrument::bass: return env(0.003f, 0.12f + 0.5f * decay, 0.55f, 0.10f);
        case Instrument::organ: return env(0.008f, 0.0f, 1.0f, 0.07f);
        case Instrument::pluck: return env(0.001f, 0.0f, 1.0f, 0.12f);
        case Instrument::strings: return env(0.30f, 0.2f, 0.85f, 0.5f + 0.8f * decay);
        case Instrument::bell: return env(0.001f, 0.8f + 3.0f * decay, 0.0f, 0.4f);
        case Instrument::lead: return env(0.01f, 0.15f, 0.7f, 0.12f);
        case Instrument::subBass: return env(0.005f, 0.2f, 0.85f, 0.10f);
        case Instrument::acidBass: return env(0.002f, 0.15f + 0.4f * decay, 0.5f, 0.08f);
        case Instrument::brass: return env(0.05f, 0.1f, 0.85f, 0.15f);
        case Instrument::sawLead: return env(0.005f, 0.1f, 0.8f, 0.15f);
        case Instrument::chip: return env(0.002f, 0.05f + 0.2f * decay, 0.7f, 0.05f);
        case Instrument::warmPad: return env(0.6f, 0.3f, 0.85f, 0.8f + 1.2f * decay);
        case Instrument::vibes: return env(0.001f, 1.5f + 3.0f * decay, 0.0f, 0.5f);
        case Instrument::marimba: return env(0.001f, 0.3f + 1.0f * decay, 0.0f, 0.2f);
        case Instrument::kalimba: return env(0.001f, 0.4f + 1.2f * decay, 0.0f, 0.25f);
        case Instrument::harp: return env(0.001f, 0.0f, 1.0f, 0.2f);
        case Instrument::flute: return env(0.08f, 0.1f, 0.9f, 0.15f);
        case Instrument::drone: return env(2.0f, 0.5f, 0.95f, 3.0f + 3.0f * decay);
        case Instrument::glassPad: return env(1.2f, 0.5f, 0.9f, 2.5f + 3.0f * decay);
        case Instrument::choirPad: return env(1.0f, 0.4f, 0.9f, 2.0f + 2.5f * decay);
        case Instrument::shimmerPad: return env(1.5f, 0.5f, 0.9f, 3.0f + 3.0f * decay);
        case Instrument::darkPad: return env(1.8f, 0.5f, 0.9f, 3.0f + 3.0f * decay);
        case Instrument::airPad: return env(1.6f, 0.5f, 0.85f, 2.5f + 2.5f * decay);
        case Instrument::bowed: return env(0.8f, 0.3f, 0.9f, 1.5f + 2.0f * decay);
        case Instrument::crystal: return env(0.6f, 1.5f, 0.6f, 3.0f + 3.0f * decay);
        case Instrument::acidSquare: return env(0.002f, 0.15f + 0.4f * decay, 0.5f, 0.08f);
        case Instrument::acidLead:   return env(0.003f, 0.2f + 0.5f * decay, 0.6f, 0.10f);
        case Instrument::squelch:    return env(0.002f, 0.12f + 0.3f * decay, 0.35f, 0.07f);
        case Instrument::acidStab:   return env(0.002f, 0.10f + 0.25f * decay, 0.0f, 0.10f);
        case Instrument::raveStab:   return env(0.003f, 0.20f + 0.35f * decay, 0.0f, 0.15f);
        case Instrument::acidPluck:  return env(0.001f, 0.12f + 0.3f * decay, 0.0f, 0.08f);
        case Instrument::aurora:     return env(2.2f, 0.5f, 0.9f, 3.5f + 3.0f * decay);
        case Instrument::tapePad:    return env(0.5f, 0.3f, 0.85f, 1.0f + 1.5f * decay);
        case Instrument::cathedral:  return env(0.9f, 0.3f, 0.95f, 2.0f + 2.0f * decay);
        case Instrument::frozen:     return env(1.4f, 0.5f, 0.9f, 3.0f + 3.0f * decay);
        case Instrument::nebula:     return env(1.8f, 0.5f, 0.85f, 3.0f + 3.0f * decay);
        case Instrument::musicBox:   return env(0.001f, 1.0f + 2.0f * decay, 0.0f, 0.4f);
        case Instrument::whiteNoise: case Instrument::pinkNoise: return env(0.01f, 0.1f, 1.0f, 0.2f);
        case Instrument::brownNoise: return env(0.05f, 0.1f, 1.0f, 0.5f);
        case Instrument::wind:       return env(1.0f, 0.3f, 0.9f, 1.5f + 1.5f * decay);
        case Instrument::waves:      return env(1.5f, 0.4f, 0.9f, 2.0f + 2.0f * decay);
        case Instrument::steam:      return env(0.005f, 0.25f + 0.8f * decay, 0.0f, 0.1f);
        case Instrument::crackle:    return env(0.01f, 0.1f, 1.0f, 0.3f);
        case Instrument::reeseBass:  return env(0.01f, 0.2f, 0.85f, 0.15f);
        case Instrument::fmBass:     return env(0.002f, 0.15f + 0.4f * decay, 0.55f, 0.10f);
        case Instrument::moogBass:   return env(0.004f, 0.2f + 0.4f * decay, 0.65f, 0.10f);
        case Instrument::wobbleBass: return env(0.005f, 0.2f, 0.9f, 0.12f);
        case Instrument::rumbleBass: return env(0.003f, 0.3f + 0.8f * decay, 0.0f, 0.25f);
        case Instrument::pluckBass:  return env(0.001f, 0.0f, 1.0f, 0.15f);
        case Instrument::clarinet:   return env(0.05f, 0.1f, 0.9f, 0.12f);
        case Instrument::oboe:       return env(0.04f, 0.1f, 0.9f, 0.12f);
        case Instrument::bassoon:    return env(0.06f, 0.1f, 0.9f, 0.15f);
        case Instrument::saxophone:  return env(0.04f, 0.1f, 0.9f, 0.12f);
        case Instrument::trumpet:    return env(0.03f, 0.1f, 0.85f, 0.10f);
        case Instrument::trombone:   return env(0.07f, 0.1f, 0.85f, 0.15f);
        case Instrument::frenchHorn: return env(0.12f, 0.15f, 0.85f, 0.25f);
        case Instrument::recorder:   return env(0.05f, 0.1f, 0.9f, 0.10f);
        case Instrument::panFlute:   return env(0.06f, 0.1f, 0.9f, 0.15f);
        case Instrument::xylophone:  return env(0.001f, 0.25f + 0.8f * decay, 0.0f, 0.10f);
        case Instrument::woodBlock:  return env(0.001f, 0.06f + 0.2f * decay, 0.0f, 0.03f);
        case Instrument::templeBlock:return env(0.001f, 0.18f + 0.5f * decay, 0.0f, 0.05f);
        case Instrument::logDrum:    return env(0.001f, 0.4f + 1.0f * decay, 0.0f, 0.15f);
        case Instrument::claves:     return env(0.001f, 0.05f + 0.15f * decay, 0.0f, 0.02f);
        case Instrument::bloom:      return env(0.7f, 0.5f, 0.9f, 2.0f + 2.5f * decay);
        case Instrument::neonBrass:  return env(0.22f, 0.4f, 0.85f, 0.8f + 1.5f * decay);
        case Instrument::syncLead:   return env(0.005f, 0.15f, 0.8f, 0.15f);
        case Instrument::chromeBass: return env(0.003f, 0.2f + 0.4f * decay, 0.7f, 0.10f);
        case Instrument::hologram:   return env(0.002f, 1.2f + 2.0f * decay, 0.2f, 1.2f);
        case Instrument::megacity:   return env(1.5f, 0.5f, 0.95f, 3.0f + 3.0f * decay);
        case Instrument::airRaid:    return env(0.8f, 0.3f, 1.0f, 1.0f + 2.0f * decay);
        case Instrument::brokenRadio: return env(0.005f, 0.1f, 0.9f, 0.1f);
        case Instrument::doomBell:   return env(0.002f, 4.0f + 4.0f * decay, 0.0f, 3.0f);
        case Instrument::ironClang:  return env(0.001f, 0.35f + 0.7f * decay, 0.0f, 0.2f);
        case Instrument::reactorHum: return env(0.6f, 0.2f, 1.0f, 1.0f);
        case Instrument::analogBrass: return env(0.04f, 0.3f, 0.8f, 0.2f + 0.4f * decay);
        case Instrument::brassStab:  return env(0.008f, 0.2f + 0.5f * decay, 0.0f, 0.15f);
        case Instrument::braam:      return env(0.12f, 1.0f, 0.8f, 1.0f + 2.0f * decay);
        case Instrument::softBrass:  return env(0.18f, 0.3f, 0.85f, 0.4f + 0.8f * decay);
        case Instrument::laserBrass: return env(0.02f, 0.25f, 0.8f, 0.2f + 0.4f * decay);
        case Instrument::theremin:   return env(0.25f, 0.2f, 0.95f, 0.5f + 0.8f * decay);
        case Instrument::ghostChoir: return env(1.5f, 0.4f, 0.9f, 3.0f + 3.0f * decay);
        case Instrument::hauntedBox: return env(0.002f, 1.5f + 2.0f * decay, 0.0f, 1.2f);
        case Instrument::whispers:   return env(0.4f, 0.2f, 0.9f, 0.8f + 1.2f * decay);
        case Instrument::glassHarmonica: return env(0.7f, 0.5f, 0.8f, 2.0f + 2.0f * decay);
        case Instrument::paChime:    return env(0.003f, 2.2f + 2.5f * decay, 0.0f, 1.6f);
        case Instrument::synth: return env(0.005f, 0.25f, 0.6f, 0.25f);
        default: return env(0.005f, 0.25f, 0.6f, 0.25f);
    }
}

namespace engine
{

ToneEngine::ToneEngine()
{
    pool.addVoices(8, *this);
}

void ToneVoice::prepare(double newRate)
{
    setSampleRate(newRate);
    adsr.setSampleRate(newRate);
    filter.prepare(newRate);
    filter.setType(TptFilter::Type::lowpass);
}

void ToneVoice::updateIncrement()
{
    inc = baseFreq * pitchRatio * std::pow(2.0, bend / 12.0) / getSampleRate();
}

void ToneVoice::startNote(int midiNote, float velocity, int pitchWheel)
{
    kind = engine.getKind();
    const auto* p = engine.getParams();
    const float tone = p != nullptr ? p->cutoff.load() : 0.5f;
    decay = p != nullptr ? p->resonance.load() : 0.5f;

    baseFreq = noteHz(midiNote);
    bend = (pitchWheel - 8192) / 8192.0 * 2.0;
    level = velocity;
    age = 0.0;
    for (auto& x : ph) x = 0.0;
    filter.reset();
    filter.setType(kind == Instrument::wind ? TptFilter::Type::bandpass
                   : kind == Instrument::steam ? TptFilter::Type::highpass
                   : TptFilter::Type::lowpass);
    lastOut = 0.0f;
    pk[0] = pk[1] = pk[2] = 0.0;
    brown = 0.0;
    lfo = 0.0;
    band.reset();
    band.setType(TptFilter::Type::bandpass);
    gust = gustFrom = gustTo = 0.0f;
    held = 0.0f;
    gustLeft = gustPos = holdLeft = 0;
    updateIncrement();
    (void) tone;

    {
        const auto de = instrumentDefaultEnv(kind, decay);
        adsr.setParameters({ de.attack, de.decay, de.sustain, de.release });
    }

    if (p != nullptr && p->envCustom.load())   // the track's own envelope replaces the sound's default
        adsr.setParameters({ p->envA.load(), p->envD.load(), p->envS.load(), p->envR.load() });

    if (kind == Instrument::pluck || kind == Instrument::harp || kind == Instrument::pluckBass)
    {
        const double f = std::max(40.0, baseFreq * pitchRatio);
        lineLen = std::clamp((int) std::round(getSampleRate() / f), 2, maxDelay - 1);
        for (int i = 0; i < lineLen; ++i)
            line[(size_t) i] = rng.nextFloat() * 2.0f - 1.0f;   // the noise burst that is the "pick"
        linePos = 0;
        damp = kind == Instrument::pluckBass ? 0.992f + 0.0075f * decay                                              // a bass string: long, round
             : (kind == Instrument::harp ? 0.990f : 0.980f) + (kind == Instrument::harp ? 0.0095f : 0.0195f) * decay;   // closer to 1 = rings longer
    }
    adsr.noteOn();
}

void ToneVoice::stopNote(bool allowTailOff)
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
        case Instrument::pluckBass:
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
            const double vib = 1.0 + 0.004 * std::sin(twoPi * 5.2 * age) * std::min(1.0, age * 3.0);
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
        case Instrument::reeseBass:
        {
            // Three saws, detuned against each other and slowly drifting: the classic growling Reese, plus a sub sine.
            const double drift = 0.003 * std::sin(twoPi * 0.35 * age);
            static const double det[3] = { 0.9925, 1.0, 1.0075 };
            double s = 0.0;
            for (int k = 0; k < 3; ++k)
            {
                const double i = inc * (det[k] + (k == 0 ? -drift : k == 2 ? drift : 0.0));
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            const double sub = std::sin(twoPi * ph[3]);
            ph[3] = wrap(ph[3] + inc * 0.5);
            return (float) (0.4 * s + 0.6 * sub);
        }
        case Instrument::fmBass:
        {
            // Two-operator FM: a sine carrier modulated at the same pitch; the modulation dies away with the note, plus a sub.
            const double idx = (1.2 + 4.0 * tone) * std::exp(-age * (4.0 + 4.0 * (1.0 - decay)));
            const double s = std::sin(twoPi * ph[0] + idx * std::sin(twoPi * ph[1]));
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc);
            const double sub = std::sin(twoPi * ph[2]);
            ph[2] = wrap(ph[2] + inc * 0.5);
            return (float) (0.7 * s + 0.5 * sub);
        }
        case Instrument::moogBass:
        {
            // Saw and square, slightly apart, and a sub: fat and round (the ladder-style filter sweep is in renderNextBlock).
            const double saw = sawOf(ph[0], inc * 1.003);
            const double sq = sawOf(ph[1], inc) - sawOf(wrap(ph[1] + 0.5), inc);
            const double sub = std::sin(twoPi * ph[2]);
            ph[0] = wrap(ph[0] + inc * 1.003);
            ph[1] = wrap(ph[1] + inc);
            ph[2] = wrap(ph[2] + inc * 0.5);
            return (float) (0.45 * saw + 0.4 * sq + 0.6 * sub);
        }
        case Instrument::wobbleBass:
        {
            const double saw = sawOf(ph[0], inc);
            const double sq = sawOf(ph[1], inc * 0.5) - sawOf(wrap(ph[1] + 0.5), inc * 0.5);
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * 0.5);
            lfo += extras::wobbleHz(extra(0)) / sr;   // the filter's wobble (see renderNextBlock)
            return (float) (0.6 * saw + 0.5 * sq);
        }
        case Instrument::rumbleBass:
        {
            // A deep sine pushed into saturation: the dark "rumble" under a techno kick.
            const double s = std::tanh(2.6 * std::sin(twoPi * ph[0]));
            ph[0] = wrap(ph[0] + inc);
            const double sub = std::sin(twoPi * ph[1]);
            ph[1] = wrap(ph[1] + inc * 0.5);
            return (float) (0.55 * s + 0.4 * sub);
        }
        case Instrument::acidSquare:
        {
            const double pulse = sawOf(ph[0], inc) - sawOf(wrap(ph[0] + 0.5), inc);   // square wave
            ph[0] = wrap(ph[0] + inc);
            return (float) (pulse * 0.8);
        }
        case Instrument::acidLead:
        case Instrument::squelch:
        case Instrument::acidPluck:
        {
            const double s = sawOf(ph[0], inc);
            const double sub = std::sin(twoPi * ph[1]);
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * 0.5);   // sub octave for the pluck
            return (float) (kind == Instrument::acidPluck ? 0.8 * s + 0.4 * sub : s);
        }
        case Instrument::acidStab:
        case Instrument::raveStab:
        {
            const int voices = kind == Instrument::raveStab ? 5 : 3;
            static const double detune[5] = { 0.985, 0.993, 1.0, 1.007, 1.015 };
            double s = 0.0;
            for (int k = 0; k < voices; ++k)
            {
                const double i = inc * detune[k + (voices == 3 ? 1 : 0)];
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            return (float) (s / (voices == 5 ? 3.0 : 2.2));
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
            const double vib = 1.0 + 0.003 * std::sin(twoPi * 5.5 * age) * std::min(1.0, age * 2.0);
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
        case Instrument::neonBrass:
        {
            // The big film-score synth brass: wide detuned saws and an octave below, with a vibrato that comes in late.
            const double vib = 1.0 + 0.005 * std::sin(twoPi * 5.0 * age) * std::clamp(age - 0.5, 0.0, 1.0);
            static const double detune[3] = { 0.991, 1.0, 1.009 };
            double s = 0.0;
            for (int k = 0; k < 3; ++k)
            {
                const double i = inc * detune[k] * vib;
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            s += 0.6 * sawOf(ph[3], inc * 0.5 * vib);
            ph[3] = wrap(ph[3] + inc * 0.5 * vib);
            return (float) (s * 0.3);
        }
        case Instrument::syncLead:
        {
            // Hard sync: a second saw restarts with every cycle of the first; its pitch sweeps down, which "tears" the start.
            const double ratio = 1.6 + 2.4 * std::exp(-age * (2.0 + 3.0 * (1.0 - decay))) + 0.25 * std::sin(twoPi * 0.6 * age);
            const double s = sawOf(ph[1], inc * ratio);
            ph[0] += inc;
            ph[1] = wrap(ph[1] + inc * ratio);
            if (ph[0] >= 1.0)
            {
                ph[0] -= std::floor(ph[0]);   // (a very high note can pass more than one cycle in a sample)
                ph[1] = wrap(ph[0] * ratio);
            }
            return (float) (std::tanh(1.8 * s) * 0.55);
        }
        case Instrument::chromeBass:
        {
            // A saw and a moving pulse driven hard into distortion, on top of a clean sub.
            const double duty = 0.5 + 0.35 * std::sin(twoPi * 1.3 * age);
            const double saw = sawOf(ph[0], inc);
            const double pulse = sawOf(ph[1], inc * 1.006) - sawOf(wrap(ph[1] + duty), inc * 1.006);
            const double sub = std::sin(twoPi * ph[2]);
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * 1.006);
            ph[2] = wrap(ph[2] + inc * 0.5);
            return (float) (0.55 * std::tanh(2.8 * (saw + 0.8 * pulse)) + 0.4 * sub);
        }
        case Instrument::hologram:
        {
            // Glassy digital keys: FM with a high modulator that fades, doubled slightly apart so it shimmers.
            const double idx = (0.8 + 2.5 * tone) * std::exp(-age * 2.5) + 0.25;
            const double a = std::sin(twoPi * ph[0] + idx * std::sin(twoPi * ph[1]));
            const double b = std::sin(twoPi * ph[2] + 0.5 * idx * std::sin(twoPi * ph[3]));
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * 7.0);
            ph[2] = wrap(ph[2] + inc * 2.004);
            ph[3] = wrap(ph[3] + inc * 2.004);
            const double flicker = 0.85 + 0.15 * std::sin(twoPi * 7.0 * age);
            return (float) ((0.6 * a + 0.35 * b) * flicker * 0.75);
        }
        case Instrument::megacity:
        {
            // A wall of low detuned saws with a fifth and a sub, and a little hiss like distant rain.
            static const double ratio[4] = { 0.994, 1.006, 1.4983, 0.5 };
            static const double amp[4] = { 0.8, 0.8, 0.35, 0.9 };
            double s = 0.0;
            for (int k = 0; k < 4; ++k)
            {
                const double i = inc * ratio[k];
                s += amp[k] * sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            return (float) (s * 0.28 + (rng.nextFloat() * 2.0f - 1.0f) * 0.04);
        }
        case Instrument::airRaid:
        {
            // A siren: the pitch winds up and down around the key.
            const double wail = std::pow(2.0, (5.0 * std::sin(twoPi * 0.22 * age - 1.57)) / 12.0);
            const double i = inc * wail;
            const double a = sawOf(ph[0], i) - sawOf(wrap(ph[0] + 0.5), i);
            const double b = sawOf(ph[1], i * 1.012);
            ph[0] = wrap(ph[0] + i);
            ph[1] = wrap(ph[1] + i * 1.012);
            return (float) (0.4 * a + 0.3 * b);
        }
        case Instrument::brokenRadio:
        {
            // A tone through a dying receiver: held in coarse steps, buried in static, now and then cutting out.
            if (holdLeft <= 0)
            {
                holdLeft = std::max(1, (int) (getSampleRate() / (2500.0 + 6000.0 * tone)));
                const double square = ph[0] < 0.5 ? 1.0 : -1.0;
                held = (float) (std::round((0.55 * square + 0.45 * (rng.nextFloat() * 2.0f - 1.0f)) * 5.0) / 5.0);
            }
            --holdLeft;
            if (gustLeft <= 0)
            {
                gustLeft = (int) (getSampleRate() * (0.03 + 0.14 * rng.nextFloat()));
                gust = rng.nextFloat() < 0.22f ? 0.08f : 0.6f + 0.4f * rng.nextFloat();
            }
            --gustLeft;
            ph[0] = wrap(ph[0] + inc * (1.0 + 0.01 * std::sin(twoPi * 0.8 * age)));
            return held * gust * 0.6f;
        }
        case Instrument::doomBell:
        {
            // A huge cracked bell: partials that do not fit together, the high ones dying first, the low ones beating.
            static const double ratio[6] = { 0.5, 0.503, 1.19, 1.56, 2.0, 2.74 };
            static const double amp[6]   = { 0.8, 0.7, 0.6, 0.45, 0.35, 0.3 };
            static const double fade[6]  = { 0.15, 0.15, 0.4, 0.7, 1.0, 1.8 };
            double s = 0.0;
            for (int k = 0; k < 6; ++k)
            {
                s += amp[k] * std::exp(-age * fade[k]) * std::sin(twoPi * ph[k]);
                ph[k] = wrap(ph[k] + inc * ratio[k]);
            }
            return (float) (s * 0.42);
        }
        case Instrument::ironClang:
        {
            // Struck metal: two FM pairs at ratios that never line up, and a burst of noise for the hit.
            const double idx = (2.0 + 5.0 * tone) * std::exp(-age * 6.0) + 0.8;
            const double a = std::sin(twoPi * ph[0] + idx * std::sin(twoPi * ph[1]));
            const double b = std::sin(twoPi * ph[2] + idx * std::sin(twoPi * ph[3]));
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * 1.414);
            ph[2] = wrap(ph[2] + inc * 2.31);
            ph[3] = wrap(ph[3] + inc * 3.73);
            const double hit = (rng.nextFloat() * 2.0f - 1.0f) * std::exp(-age * 60.0);
            return (float) (std::tanh(1.6 * (a + 0.7 * b + hit)) * 0.5);
        }
        case Instrument::reactorHum:
        {
            // An electrical hum: low harmonics, a throb, and a thin buzz on top.
            const double base = std::sin(twoPi * ph[0]) + 0.6 * std::sin(twoPi * ph[1]) + 0.35 * std::sin(twoPi * ph[2]);
            const double buzz = std::tanh(6.0 * std::sin(twoPi * ph[3])) * (0.05 + 0.2 * tone);
            ph[0] = wrap(ph[0] + inc * 0.5);
            ph[1] = wrap(ph[1] + inc);
            ph[2] = wrap(ph[2] + inc * 1.5);
            ph[3] = wrap(ph[3] + inc * 2.003);
            const double throb = 0.8 + 0.2 * std::sin(twoPi * 6.3 * age);
            return (float) ((0.45 * base + buzz) * throb);
        }
        case Instrument::analogBrass:
        case Instrument::brassStab:
        case Instrument::braam:
        case Instrument::softBrass:
        case Instrument::laserBrass:
        {
            // The synth brass family: a few detuned saws. What sets them apart is here and in their filter sweeps.
            const int count = kind == Instrument::brassStab ? 5 : kind == Instrument::softBrass ? 2 : 3;
            const double spread = kind == Instrument::brassStab ? 0.007 : kind == Instrument::softBrass ? 0.003 : 0.008;
            double pitch = 1.0;
            if (kind == Instrument::laserBrass)        // swoops down onto the note from above
                pitch = std::pow(2.0, 7.0 * std::exp(-age * 18.0) / 12.0);
            else if (kind == Instrument::braam)        // sags a little, like a huge horn running out of breath
                pitch = std::pow(2.0, -0.35 * (1.0 - std::exp(-age * 0.7)) / 12.0);
            else if (kind == Instrument::softBrass)
                pitch = 1.0 + 0.004 * std::sin(twoPi * 5.0 * age) * std::clamp(age - 0.4, 0.0, 1.0);
            const double low = kind == Instrument::braam ? 0.5 : 1.0;
            double s = 0.0;
            for (int k = 0; k < count; ++k)
            {
                const double i = inc * pitch * low * (1.0 + spread * (k - 0.5 * (count - 1)));
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            s /= 0.7 * count + 0.6;
            if (kind == Instrument::analogBrass)       // a square an octave below gives it body
            {
                s = 0.8 * s + 0.2 * (sawOf(ph[5], inc * 0.5) - sawOf(wrap(ph[5] + 0.5), inc * 0.5));
                ph[5] = wrap(ph[5] + inc * 0.5);
            }
            else if (kind == Instrument::braam)        // two octaves of weight, driven until it snarls
            {
                s = std::tanh(2.4 * (s + 0.6 * sawOf(ph[5], inc * pitch * 0.251))) * 0.6;
                ph[5] = wrap(ph[5] + inc * pitch * 0.251);
            }
            return (float) s;
        }
        case Instrument::theremin:
        {
            // A nearly pure tone that slides up into the note and then quavers widely.
            const double slide = std::pow(2.0, -3.0 * std::exp(-age * 9.0) / 12.0);
            const double vib = 1.0 + 0.016 * std::sin(twoPi * 5.6 * age) * std::clamp(age * 1.6, 0.0, 1.0);
            const double i = inc * slide * vib;
            const double s = std::sin(twoPi * ph[0]) + 0.18 * std::sin(twoPi * ph[1]) + 0.06 * std::sin(twoPi * ph[2]);
            ph[0] = wrap(ph[0] + i);
            ph[1] = wrap(ph[1] + i * 2.0);
            ph[2] = wrap(ph[2] + i * 3.0);
            return (float) (s * 0.55);
        }
        case Instrument::ghostChoir:
        {
            // Four faint voices that each drift out of tune at their own pace, one of them a tritone away, and some breath.
            static const double ratio[4] = { 1.0, 1.003, 2.0, 1.4142 };
            static const double amp[4]   = { 0.8, 0.7, 0.3, 0.22 };
            static const double speed[4] = { 0.13, 0.19, 0.11, 0.07 };
            double s = 0.0;
            for (int k = 0; k < 4; ++k)
            {
                const double i = inc * ratio[k] * (1.0 + 0.009 * std::sin(twoPi * speed[k] * age + 2.1 * k));
                s += amp[k] * (0.7 * std::sin(twoPi * ph[k]) + 0.3 * sawOf(ph[k], i));
                ph[k] = wrap(ph[k] + i);
            }
            return (float) (s * 0.3 + (rng.nextFloat() * 2.0f - 1.0f) * 0.035);
        }
        case Instrument::hauntedBox:
        {
            // A music box gone wrong: a sour second tine, and the pitch sags and wavers like a tired spring.
            const double sag = 1.0 - 0.012 * (1.0 - std::exp(-age * 0.9)) + 0.006 * std::sin(twoPi * 3.1 * age);
            const double a = std::sin(twoPi * ph[0] + 1.4 * std::exp(-age * 5.0) * std::sin(twoPi * ph[1]));
            const double b = std::sin(twoPi * ph[2]) * std::exp(-age * 1.5);
            ph[0] = wrap(ph[0] + inc * 2.0 * sag);
            ph[1] = wrap(ph[1] + inc * 6.0 * sag);
            ph[2] = wrap(ph[2] + inc * 2.0 * 1.0595 * sag);   // a semitone off
            return (float) (0.55 * a + 0.25 * b);
        }
        case Instrument::whispers:
        {
            // Breath shaped like speech: a narrow band of noise whose "vowel" and loudness change every few syllables.
            if (gustLeft <= 0)
            {
                gustFrom = gustTo;
                held = (float) (600.0 + 2200.0 * rng.nextFloat());   // the next vowel
                gustTo = rng.nextFloat() < 0.2f ? 0.1f : 0.45f + 0.55f * rng.nextFloat();
                gustPos = gustLeft = (int) (getSampleRate() * (0.08 + 0.2 * rng.nextFloat()));
                band.setCutoffFrequency((float) (std::min(held * (0.6 + 0.8 * tone), 0.45 * sr) * 44100.0 / sr));   // (this filter counts in 44.1 kHz; past Nyquist it would blow up)
                band.setResonance(5.0f);
            }
            const float at = 1.0f - (float) gustLeft / (float) std::max(1, gustPos);
            --gustLeft;
            gust = gustFrom + (gustTo - gustFrom) * at;
            const double hum = std::sin(twoPi * ph[0]) * 0.07;   // the key is only faintly there
            ph[0] = wrap(ph[0] + inc);
            return (float) (band.processSample(rng.nextFloat() * 2.0f - 1.0f) * gust * 0.55 + hum);
        }
        case Instrument::glassHarmonica:
        {
            // Rubbed glass: pure, singing partials that shiver against each other.
            const double s = std::sin(twoPi * ph[0]) + std::sin(twoPi * ph[1]) * 0.8
                           + 0.3 * std::sin(twoPi * ph[2]) + 0.12 * std::sin(twoPi * ph[3]);
            ph[0] = wrap(ph[0] + inc * 2.0);
            ph[1] = wrap(ph[1] + inc * 2.0 + 3.0 / getSampleRate());   // 3 Hz apart: a slow shiver
            ph[2] = wrap(ph[2] + inc * 4.64);
            ph[3] = wrap(ph[3] + inc * 8.5);
            return (float) (s * 0.3);
        }
        case Instrument::paChime:
        {
            // The "ding-dong" before an announcement: a round, steady mallet tone with a short bright strike.
            const double strike = (0.5 + 1.2 * tone) * std::exp(-age * 7.0);
            const double s = std::sin(twoPi * ph[0] + strike * std::sin(twoPi * ph[1]))
                           + 0.16 * std::sin(twoPi * ph[2]) * std::exp(-age * 1.8);
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * 4.0);
            ph[2] = wrap(ph[2] + inc * 2.0);
            return (float) (s * 0.6);
        }
        case Instrument::bloom:
        {
            // Detuned saws, and an octave and a twelfth above that unfold one after the other while the note is held.
            static const double detune[4] = { 0.993, 0.998, 1.002, 1.007 };
            double s = 0.0;
            for (int k = 0; k < 4; ++k)
            {
                const double i = inc * detune[k];
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            const double octave = std::sin(twoPi * ph[4]) * (1.0 - std::exp(-age * 0.8));
            const double twelfth = std::sin(twoPi * ph[5]) * (1.0 - std::exp(-age * 0.35));
            ph[4] = wrap(ph[4] + inc * 2.003);
            ph[5] = wrap(ph[5] + inc * 2.997);
            return (float) (0.22 * s + 0.28 * octave + 0.18 * twelfth);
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
            const double vib = 1.0 + 0.004 * std::sin(twoPi * 5.0 * age) * std::min(1.0, age * 1.5);
            const double s = std::sin(twoPi * ph[0]) + 0.2 * std::sin(twoPi * ph[1]);
            ph[0] = wrap(ph[0] + inc * vib);
            ph[1] = wrap(ph[1] + inc * vib * 2.0);
            const double breath = (rng.nextFloat() * 2.0f - 1.0f) * (0.03 + 0.05 * tone);
            return (float) (s * 0.7 + breath);
        }
        case Instrument::clarinet:
        {
            static const double amp[9] = { 1.0, 0.02, 0.5, 0.02, 0.25, 0.02, 0.12, 0.0, 0.06 };   // odd harmonics only: hollow, woody
            const double vib = 1.0 + 0.003 * std::sin(twoPi * 5.2 * age) * std::min(1.0, age);
            return (float) (additive(ph[0], inc * vib, amp, 9) * 0.55 + (rng.nextFloat() * 2.0f - 1.0f) * 0.015);
        }
        case Instrument::oboe:
        {
            static const double amp[8] = { 1.0, 0.9, 0.7, 0.5, 0.4, 0.25, 0.15, 0.1 };   // strong middle harmonics: nasal
            const double vib = 1.0 + 0.005 * std::sin(twoPi * 5.6 * age) * std::min(1.0, age * 1.5);
            return (float) (additive(ph[0], inc * vib, amp, 8) * 0.45);
        }
        case Instrument::bassoon:
        {
            static const double amp[8] = { 1.0, 0.8, 0.6, 0.45, 0.3, 0.2, 0.12, 0.08 };
            const double vib = 1.0 + 0.003 * std::sin(twoPi * 4.8 * age) * std::min(1.0, age);
            return (float) (additive(ph[0], inc * vib, amp, 8) * 0.5);
        }
        case Instrument::saxophone:
        {
            const double vib = 1.0 + 0.006 * std::sin(twoPi * 5.5 * age) * std::clamp((age - 0.25) * 2.0, 0.0, 1.0);   // vibrato comes in after the start
            const double growl = 1.0 - 0.12 * (0.5 + 0.5 * std::sin(twoPi * 26.0 * age));
            const double s = 0.6 * sawOf(ph[0], inc * vib) + 0.4 * std::sin(twoPi * ph[1]);
            ph[0] = wrap(ph[0] + inc * vib);
            ph[1] = wrap(ph[1] + inc * vib * 2.0);
            return (float) (s * growl * 0.7 + (rng.nextFloat() * 2.0f - 1.0f) * 0.03);
        }
        case Instrument::trumpet:
        {
            static const double amp[10] = { 0.5, 0.9, 1.0, 0.9, 0.7, 0.55, 0.4, 0.3, 0.2, 0.15 };   // bright: the middle harmonics lead
            const double vib = 1.0 + 0.003 * std::sin(twoPi * 5.4 * age) * std::clamp((age - 0.3) * 2.0, 0.0, 1.0);
            return (float) (additive(ph[0], inc * vib, amp, 10) * 0.4);
        }
        case Instrument::trombone:
        {
            static const double amp[8] = { 1.0, 0.9, 0.7, 0.5, 0.35, 0.25, 0.15, 0.1 };
            const double vib = 1.0 + 0.003 * std::sin(twoPi * 5.0 * age) * std::clamp((age - 0.3) * 2.0, 0.0, 1.0);
            return (float) (additive(ph[0], inc * vib, amp, 8) * 0.5);
        }
        case Instrument::frenchHorn:
        {
            static const double amp[6] = { 1.0, 0.7, 0.45, 0.25, 0.12, 0.06 };   // mellow: the upper harmonics are weak
            const double vib = 1.0 + 0.002 * std::sin(twoPi * 4.8 * age) * std::clamp((age - 0.3) * 2.0, 0.0, 1.0);
            return (float) (additive(ph[0], inc * vib, amp, 6) * 0.6);
        }
        case Instrument::recorder:
        {
            static const double amp[3] = { 1.0, 0.08, 0.03 };   // nearly a sine, a little chiff at the start
            const double vib = 1.0 + 0.003 * std::sin(twoPi * 5.0 * age) * std::clamp((age - 0.4) * 2.0, 0.0, 1.0);
            const double breath = (rng.nextFloat() * 2.0f - 1.0f) * (0.012 + 0.03 * std::exp(-age * 10.0));
            return (float) (additive(ph[0], inc * vib, amp, 3) * 0.7 + breath);
        }
        case Instrument::panFlute:
        {
            static const double amp[2] = { 1.0, 0.1 };
            const double vib = 1.0 + 0.003 * std::sin(twoPi * 4.6 * age) * std::min(1.0, age);
            const double breath = (rng.nextFloat() * 2.0f - 1.0f) * (0.012 + 0.03 * tone) * (1.0 + 1.5 * std::exp(-age * 6.0));   // airy
            return (float) (additive(ph[0], inc * vib, amp, 2) * 0.65 + breath);
        }
        case Instrument::xylophone:
        {
            // A wooden bar: the fundamental plus partials at 3x and about 6x that die away much faster (that is the "tok").
            const double th = twoPi * ph[0];
            const double up = 0.3 + 0.9 * tone;
            const double s = std::sin(th) + up * 0.55 * std::exp(-age * 18.0) * std::sin(3.0 * th) + up * 0.3 * std::exp(-age * 35.0) * std::sin(6.1 * th)
                           + (rng.nextFloat() * 2.0f - 1.0f) * 0.15 * std::exp(-age * 120.0);   // the click of the mallet
            ph[0] = wrap(ph[0] + inc);
            return (float) (s * 0.5);
        }
        case Instrument::woodBlock:
        {
            // Two short, hollow resonances plus a click.
            const double a = std::sin(twoPi * ph[0]) * std::exp(-age * 45.0);
            const double b = 0.6 * std::sin(twoPi * ph[1]) * std::exp(-age * 80.0);
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * (2.4 + 0.5 * tone));
            return (float) ((a + b + (rng.nextFloat() * 2.0f - 1.0f) * 0.2 * std::exp(-age * 200.0)) * 0.9);
        }
        case Instrument::templeBlock:
        {
            // Lower and rounder than the wood block: a hollow thump whose pitch sinks a little.
            const double bendF = 1.0 + 0.06 * std::exp(-age * 40.0);
            const double a = std::sin(twoPi * ph[0]) * std::exp(-age * 16.0);
            const double b = 0.35 * std::sin(twoPi * ph[1]) * std::exp(-age * 30.0);
            ph[0] = wrap(ph[0] + inc * bendF);
            ph[1] = wrap(ph[1] + inc * 1.58 * bendF);
            return (float) ((a + b) * 0.9);
        }
        case Instrument::logDrum:
        {
            // A slit drum: a round tone that drops in pitch at the start, with a hollow overtone.
            const double bendF = 1.0 + 0.09 * std::exp(-age * 28.0);
            const double a = std::sin(twoPi * ph[0]) * (0.7 + 0.3 * std::exp(-age * 3.0));
            const double b = (0.15 + 0.35 * tone) * std::sin(twoPi * ph[1]) * std::exp(-age * 9.0);
            ph[0] = wrap(ph[0] + inc * bendF);
            ph[1] = wrap(ph[1] + inc * 2.0 * bendF);
            return (float) ((a + b) * 0.7);
        }
        case Instrument::claves:
        {
            // Two hard sticks: a very short, high "tick".
            const double a = std::sin(twoPi * ph[0]) * std::exp(-age * 80.0);
            const double b = 0.5 * std::sin(twoPi * ph[1]) * std::exp(-age * 140.0);
            ph[0] = wrap(ph[0] + inc * 2.0);
            ph[1] = wrap(ph[1] + inc * 5.2);
            return (float) ((a + b) * 0.9);
        }
        case Instrument::drone:
        {
            // Two detuned saws an octave down plus a quiet fifth; the breathing comes from the filter in renderNextBlock.
            const double a = sawOf(ph[0], inc * 0.5 * 0.998), b = sawOf(ph[1], inc * 0.5 * 1.002);
            const double f = std::sin(twoPi * ph[2]);
            ph[0] = wrap(ph[0] + inc * 0.5 * 0.998);
            ph[1] = wrap(ph[1] + inc * 0.5 * 1.002);
            ph[2] = wrap(ph[2] + inc * 0.75);
            return (float) (0.4 * a + 0.4 * b + 0.25 * f);
        }
        case Instrument::glassPad:
        {
            // Additive: 1, 2, 3 and 5 times the pitch, each partial with its own slow tremolo.
            static const double ratio[4] = { 1.0, 2.0, 3.0, 5.0 };
            static const double amp[4] = { 1.0, 0.45, 0.25, 0.12 };
            double s = 0.0;
            for (int k = 0; k < 4; ++k)
            {
                const double trem = 0.65 + 0.35 * std::sin(twoPi * (0.17 + 0.09 * k) * age + k * 1.7);
                s += amp[k] * trem * std::sin(twoPi * ph[k]);
                ph[k] = wrap(ph[k] + inc * ratio[k] * (1.0 + 0.0008 * k));
            }
            return (float) (s * 0.5);
        }
        case Instrument::choirPad:
        {
            double s = 0.0;
            static const double detune[4] = { 0.994, 0.998, 1.002, 1.006 };
            const double vib = 1.0 + 0.003 * std::sin(twoPi * 4.6 * age) * std::min(1.0, age * 0.8);
            for (int k = 0; k < 4; ++k)
            {
                const double i = inc * detune[k] * vib;
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            const double breath = (rng.nextFloat() * 2.0f - 1.0f) * 0.04;
            return (float) (s * 0.22 + breath);
        }
        case Instrument::shimmerPad:
        {
            static const double ratio[4] = { 1.0, 2.0, 3.0, 4.0 };
            static const double rate[4] = { 0.11, 0.17, 0.23, 0.31 };
            double s = 0.0;
            for (int k = 0; k < 4; ++k)
            {
                const double swell = 0.5 + 0.5 * std::sin(twoPi * rate[k] * age + k * 2.1);   // partials come and go
                s += (k == 0 ? 0.8 : 0.45) * swell * std::sin(twoPi * ph[k]);
                ph[k] = wrap(ph[k] + inc * ratio[k] * (1.0 + 0.0015 * (k - 1.5)));
            }
            return (float) (s * 0.5);
        }
        case Instrument::darkPad:
        {
            double s = 0.0;
            static const double detune[3] = { 0.996, 1.0, 1.004 };
            for (int k = 0; k < 3; ++k)
            {
                const double i = inc * detune[k];
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            const double sub = std::sin(twoPi * ph[3]);
            ph[3] = wrap(ph[3] + inc * 0.5);
            return (float) (s * 0.25 + 0.5 * sub);
        }
        case Instrument::airPad:
        {
            const double s = std::sin(twoPi * ph[0]) + 0.3 * std::sin(twoPi * ph[1]);
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * 2.0);
            const double noise = (rng.nextFloat() * 2.0f - 1.0f) * (0.35 + 0.35 * tone);   // shaped by the filter
            return (float) (0.4 * s + noise);
        }
        case Instrument::bowed:
        {
            const double vib = 1.0 + 0.0045 * std::sin(twoPi * 5.0 * age) * std::min(1.0, age * 0.6);
            double s = 0.0;
            static const double detune[2] = { 0.998, 1.002 };
            for (int k = 0; k < 2; ++k)
            {
                const double i = inc * detune[k] * vib;
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            s += 0.5 * std::sin(twoPi * ph[2]);
            ph[2] = wrap(ph[2] + inc * 0.5 * vib);
            return (float) (s * 0.4);
        }
        case Instrument::crystal:
        {
            // Slow FM bell pad: the modulation index drifts up and down, so the timbre keeps changing.
            const double idx = (0.8 + 2.2 * tone) * (0.55 + 0.45 * std::sin(twoPi * 0.13 * age));
            const double mod = std::sin(twoPi * ph[1]);
            const double mod2 = std::sin(twoPi * ph[3]);
            const double s = std::sin(twoPi * ph[0] + idx * mod) + 0.3 * std::sin(twoPi * ph[2] + 0.5 * idx * mod2);
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * 2.0);
            ph[2] = wrap(ph[2] + inc * 3.01);
            ph[3] = wrap(ph[3] + inc * 4.0);
            return (float) (s * 0.5);
        }
        case Instrument::aurora:
        {
            static const double ratio[5] = { 1.0, 1.004, 2.0, 3.0, 5.0 };
            static const double amp[5]   = { 0.7, 0.5, 0.4, 0.25, 0.15 };
            static const double rate[5]  = { 0.05, 0.08, 0.11, 0.17, 0.23 };
            double s = 0.0;
            for (int k = 0; k < 5; ++k)
            {
                const double swell = 0.45 + 0.55 * std::sin(twoPi * rate[k] * age + k * 1.3);
                s += amp[k] * swell * std::sin(twoPi * ph[k]);
                ph[k] = wrap(ph[k] + inc * ratio[k]);
            }
            return (float) (s * 0.45);
        }
        case Instrument::tapePad:
        {
            const double wobble = 1.0 + 0.006 * std::sin(twoPi * 0.6 * age) + 0.002 * std::sin(twoPi * 3.7 * age + 1.0);
            const double i0 = inc * wobble, i1 = inc * wobble * 1.004;
            const double s = sawOf(ph[0], i0) * 0.6 + std::sin(twoPi * ph[1]) * 0.7 + sawOf(ph[2], i1) * 0.4;
            ph[0] = wrap(ph[0] + i0);
            ph[1] = wrap(ph[1] + i0 * 0.5);
            ph[2] = wrap(ph[2] + i1);
            return (float) (s * 0.5 + (rng.nextFloat() * 2.0f - 1.0f) * 0.012);   // tape hiss
        }
        case Instrument::cathedral:
        {
            static const double ratio[6] = { 0.5, 1.0, 2.0, 3.0, 4.0, 6.0 };
            static const double amp[6]   = { 0.8, 1.0, 0.7, 0.35, 0.3, 0.15 };
            const double trem = 0.9 + 0.1 * std::sin(twoPi * 0.4 * age);
            double s = 0.0;
            for (int h = 0; h < 6; ++h)
            {
                const double gain = h < 3 ? 1.0 : (0.2 + 0.8 * tone);
                s += amp[h] * gain * std::sin(twoPi * ph[h]);
                ph[h] = wrap(ph[h] + inc * ratio[h]);
            }
            return (float) (s * 0.3 * trem);
        }
        case Instrument::frozen:
        {
            static const double detune[5] = { 0.985, 0.992, 1.0, 1.008, 1.015 };
            double s = 0.0;
            for (int k = 0; k < 5; ++k)
            {
                const double i = inc * detune[k];
                s += sawOf(ph[k], i);
                ph[k] = wrap(ph[k] + i);
            }
            return (float) (s * 0.2);
        }
        case Instrument::nebula:
        {
            const double idx1 = (0.6 + 2.0 * tone) * (0.5 + 0.5 * std::sin(twoPi * 0.09 * age));
            const double idx2 = (0.4 + 1.5 * tone) * (0.5 + 0.5 * std::sin(twoPi * 0.14 * age + 2.0));
            const double s = std::sin(twoPi * ph[0] + idx1 * std::sin(twoPi * ph[1]))
                           + 0.6 * std::sin(twoPi * ph[2] + idx2 * std::sin(twoPi * ph[3]));
            ph[0] = wrap(ph[0] + inc);
            ph[1] = wrap(ph[1] + inc * 1.5);
            ph[2] = wrap(ph[2] + inc * 2.003);
            ph[3] = wrap(ph[3] + inc * 3.0);
            return (float) (s * 0.4 + (rng.nextFloat() * 2.0f - 1.0f) * 0.02);
        }
        case Instrument::musicBox:
        {
            static const double ratio[3] = { 1.0, 4.0, 9.6 };
            static const double amp[3]   = { 1.0, 0.35, 0.12 };
            double s = 0.0;
            for (int k = 0; k < 3; ++k)
            {
                s += amp[k] * std::exp(-age * (1.0 + 3.0 * k)) * std::sin(twoPi * ph[k]);
                ph[k] = wrap(ph[k] + inc * ratio[k]);
            }
            return (float) (s * 0.6);
        }
        case Instrument::whiteNoise:
            return shaped((rng.nextFloat() * 2.0f - 1.0f) * 0.7f);
        case Instrument::steam:
        {
            const float s = shaped((rng.nextFloat() * 2.0f - 1.0f) * 0.7f);
            lfo += extras::pulseHz(extra(0)) / sr;
            return s * (1.0f - extra(1) * (float) (0.5 - 0.5 * std::cos(twoPi * lfo)));
        }
        case Instrument::pinkNoise:
        {
            const double w = rng.nextFloat() * 2.0f - 1.0f;   // Paul Kellet's economy filter
            pk[0] = 0.99765 * pk[0] + w * 0.0990460;
            pk[1] = 0.96300 * pk[1] + w * 0.2965164;
            pk[2] = 0.57000 * pk[2] + w * 1.0526913;
            return shaped((float) ((pk[0] + pk[1] + pk[2] + w * 0.1848) * 0.25));
        }
        case Instrument::brownNoise:
        {
            const double w = rng.nextFloat() * 2.0f - 1.0f;
            brown = (brown + 0.02 * w) / 1.02;
            return shaped((float) (brown * 3.5));
        }
        case Instrument::wind:
        {
            lfo += extras::gustHz(extra(0)) / sr;
            return shaped((rng.nextFloat() * 2.0f - 1.0f) * 2.2f);   // the band-pass at the played pitch does the rest
        }
        case Instrument::waves:
        {
            const double w = rng.nextFloat() * 2.0f - 1.0f;
            brown = (brown + 0.02 * w) / 1.02;
            const double depth = extra(1);
            lfo += extras::waveHz(extra(0)) / sr;
            const double swell = (1.0 - depth) + depth * std::pow(std::max(0.0, 0.5 + 0.5 * std::sin(twoPi * lfo - 1.2)), 1.5);
            return (float) (brown * 3.5 * swell);
        }
        case Instrument::crackle:
        {
            if (rng.nextFloat() < (0.0012f + 0.0015f * decay) * std::pow(8.0f, 2.0f * extra(0) - 1.0f))
                ph[0] = 0.4 + 0.6 * rng.nextFloat();
            ph[0] *= 1.0 - 0.008 * std::pow(8.0, 1.0 - 2.0 * extra(1));
            return (float) ((rng.nextFloat() * 2.0f - 1.0f) * ph[0] * 1.5);
        }
        default:
            break;
    }
    (void) sr;
    return 0.0f;
}

float ToneVoice::extra(int k) const
{
    const auto* p = engine.getParams();
    const float own = p != nullptr ? p->extra[k].load() : -1.0f;
    if (own >= 0.0f)
        return own;
    extras::Spec specs[numSoundExtras] {};
    return k < extras::of(kind, specs) ? specs[k].standard : 0.0f;
}

float ToneVoice::shaped(float s)
{
    const bool noise = kind == Instrument::whiteNoise || kind == Instrument::pinkNoise || kind == Instrument::brownNoise;
    const float random = extra(noise || kind == Instrument::steam ? 2 : 3);
    const float grain = noise || kind == Instrument::steam ? extra(3) : 0.0f;
    if (grain > 0.0f)   // the value is held for a while: coarser, down to a crunch
    {
        if (--holdLeft <= 0)
        {
            held = s;
            holdLeft = 1 + (int) (grain * grain * getSampleRate() / 800.0);
        }
        s = held;
    }
    if (noise)
    {
        // "Freq" says where the noise sits, "Focus" how narrow: from a wide, gentle lift to only that band.
        const float focus = extra(1);
        // (a low band holds less of the noise: made up for, so that it does not vanish)
        const float gain = 2.5f * jlimit(0.6f, 4.0f, std::sqrt(1000.0f / extras::noiseHz(extra(0))));
        s += (0.65f + 0.35f * focus) * (gain * band.processSample(s) - s);
    }
    if (random > 0.0f)   // the volume wanders from one random level to the next; "Smooth" says how it gets there
    {
        const double smooth = noise ? 2.0 * extra(4) - 1.0 : 0.0;   // -1 hard steps .. 0 as designed .. +1 one long, soft fade
        const double step = 0.15 * std::pow(16.0, std::max(0.0, smooth));                        // to 2.4 s
        const double ramp = smooth > 0.0 ? step * (0.6 + 0.4 * smooth) : 0.09 * std::pow(90.0, smooth);   // all of the step at +1
        const int stepLen = (int) (step * getSampleRate());
        if (gustLeft <= 0)
        {
            gustFrom = gust;
            gustTo = -36.0f * random * rng.nextFloat();
            gustLeft = stepLen;
            gustPos = 0;
        }
        gustLeft = std::min(gustLeft, stepLen) - 1;   // (turning "Smooth" down takes effect at once)
        const double at = std::min(1.0, ++gustPos / std::max(1.0, ramp * getSampleRate()));
        gust = (float) (gustFrom + (gustTo - gustFrom) * (0.5 - 0.5 * std::cos(0.5 * twoPi * at)));   // no corners at either end
        s *= (1.0f + 0.8f * random) * std::pow(10.0f, gust / 20.0f);
    }
    return s;
}

void ToneVoice::renderNextBlock(AudioView& out, int start, int num)
{
    if (!adsr.isActive())
        return;

    const auto* p = engine.getParams();
    const float tone = p != nullptr ? p->cutoff.load() : 0.5f;
    const int channels = out.numChannels;

    // The tone control is a low-pass cutoff (not for the pluck/organ/bell, which shape their own tone).
    const bool filtered = kind == Instrument::bass || kind == Instrument::strings || kind == Instrument::lead
                       || kind == Instrument::acidBass || kind == Instrument::brass || kind == Instrument::sawLead
                       || kind == Instrument::warmPad || kind == Instrument::chip || kind == Instrument::bloom
                       || kind == Instrument::neonBrass || kind == Instrument::syncLead || kind == Instrument::chromeBass
                       || kind == Instrument::megacity || kind == Instrument::airRaid
                       || kind == Instrument::analogBrass || kind == Instrument::brassStab || kind == Instrument::braam
                       || kind == Instrument::softBrass || kind == Instrument::laserBrass
                       || kind == Instrument::drone || kind == Instrument::choirPad || kind == Instrument::darkPad
                       || kind == Instrument::airPad || kind == Instrument::bowed
                       || kind == Instrument::acidSquare || kind == Instrument::acidLead || kind == Instrument::squelch
                       || kind == Instrument::acidStab || kind == Instrument::raveStab || kind == Instrument::acidPluck
                       || kind == Instrument::tapePad || kind == Instrument::frozen
                       || kind == Instrument::whiteNoise || kind == Instrument::pinkNoise || kind == Instrument::brownNoise
                       || kind == Instrument::wind || kind == Instrument::waves || kind == Instrument::steam || kind == Instrument::crackle
                       || kind == Instrument::reeseBass || kind == Instrument::fmBass || kind == Instrument::moogBass
                       || kind == Instrument::wobbleBass || kind == Instrument::rumbleBass
                       || kind == Instrument::clarinet || kind == Instrument::oboe || kind == Instrument::bassoon || kind == Instrument::saxophone
                       || kind == Instrument::trumpet || kind == Instrument::trombone || kind == Instrument::frenchHorn;
    // A filter set at or above half the sample rate blows up (only possible below about 40 kHz).
    const float highest = std::min(18000.0f, 0.45f * (float) getSampleRate());
    if (filtered)
    {
        const bool lowKind = kind == Instrument::bass || kind == Instrument::acidBass || kind == Instrument::acidSquare
                          || kind == Instrument::reeseBass || kind == Instrument::fmBass || kind == Instrument::moogBass
                          || kind == Instrument::wobbleBass || kind == Instrument::rumbleBass || kind == Instrument::chromeBass
                          || kind == Instrument::bassoon || kind == Instrument::trombone || kind == Instrument::frenchHorn;
        const float base = lowKind ? 120.0f : 300.0f;
        float cutoff = base * std::pow(60.0f, tone);
        float q = 0.7f + 0.5f * tone;
        if (kind == Instrument::acidBass)
        {
            cutoff *= 0.4f + 4.0f * (float) std::exp(-age * (5.0 + 6.0 * (1.0 - decay)));   // the "wow" sweep
            q = 2.5f + 3.0f * tone;
        }
        else if (kind == Instrument::acidSquare)
        {
            cutoff *= 0.35f + 4.0f * (float) std::exp(-age * (5.0 + 6.0 * (1.0 - decay)));
            q = 2.2f + 3.0f * tone;
        }
        else if (kind == Instrument::acidLead)
        {
            cutoff *= 0.3f + 5.0f * (float) std::exp(-age * (3.5 + 5.0 * (1.0 - decay)));
            q = 2.0f + 3.5f * tone;
        }
        else if (kind == Instrument::squelch)
        {
            cutoff *= 0.2f + 8.0f * (float) std::exp(-age * (8.0 + 8.0 * (1.0 - decay)));   // big, fast zap
            q = 4.0f + 2.5f * tone;
        }
        else if (kind == Instrument::acidStab)
        {
            cutoff *= 0.3f + 6.0f * (float) std::exp(-age * (10.0 + 8.0 * (1.0 - decay)));
            q = 1.5f + 2.5f * tone;
        }
        else if (kind == Instrument::raveStab)
        {
            cutoff *= 0.25f + 7.0f * (float) std::exp(-age * (7.0 + 7.0 * (1.0 - decay)));
            q = 1.0f + 1.5f * tone;
        }
        else if (kind == Instrument::acidPluck)
        {
            cutoff *= 0.3f + 4.0f * (float) std::exp(-age * (12.0 + 6.0 * (1.0 - decay)));
            q = 3.0f + 2.0f * tone;
        }
        else if (kind == Instrument::reeseBass)
        {
            cutoff = jlimit(120.0f, 2400.0f, cutoff) * (0.7f + 0.3f * (float) std::sin(twoPi * 0.5 * age));   // slow movement in the growl
            q = 1.0f + 1.0f * tone;
        }
        else if (kind == Instrument::fmBass)
            cutoff = jlimit(300.0f, 9000.0f, cutoff * 2.0f);
        else if (kind == Instrument::moogBass)
        {
            cutoff *= 0.5f + 2.0f * (float) std::exp(-age * (5.0 + 5.0 * (1.0 - decay)));   // a round sweep on every note
            q = 1.6f + 1.8f * tone;
        }
        else if (kind == Instrument::wobbleBass)
        {
            const float depth = extra(1);
            const float swing = 0.5f + 0.5f * (float) std::sin(twoPi * lfo - 1.57);   // starts closed
            cutoff *= 0.12f + 1.1f * (swing * depth + 0.5f * (1.0f - depth));
            q = 3.0f + 2.5f * tone;
        }
        else if (kind == Instrument::rumbleBass)
            cutoff = jlimit(80.0f, 700.0f, cutoff);
        else if (kind == Instrument::clarinet)
            cutoff = jlimit(500.0f, 4500.0f, cutoff);
        else if (kind == Instrument::oboe)
            cutoff = jlimit(900.0f, 6000.0f, cutoff);
        else if (kind == Instrument::bassoon)
            cutoff = jlimit(300.0f, 2200.0f, cutoff * 1.5f);
        else if (kind == Instrument::saxophone)
            cutoff = jlimit(600.0f, 5000.0f, cutoff) * (0.5f + 0.5f * (1.0f - (float) std::exp(-age * 12.0)));
        else if (kind == Instrument::trumpet)
            cutoff = jlimit(700.0f, 8000.0f, cutoff) * (0.2f + 0.8f * (1.0f - (float) std::exp(-age * 14.0)));   // a quick "blat" as the note opens
        else if (kind == Instrument::trombone)
            cutoff = jlimit(300.0f, 3500.0f, cutoff * 1.5f) * (0.3f + 0.7f * (1.0f - (float) std::exp(-age * 6.0)));
        else if (kind == Instrument::frenchHorn)
            cutoff = jlimit(250.0f, 2200.0f, cutoff * 1.5f) * (0.35f + 0.65f * (1.0f - (float) std::exp(-age * 4.0)));
        else if (kind == Instrument::brass)
            cutoff *= 0.25f + 0.75f * (1.0f - (float) std::exp(-age * 9.0));               // opens up after the attack
        else if (kind == Instrument::warmPad)
            cutoff = std::min(cutoff, 3500.0f);
        else if (kind == Instrument::drone)
            cutoff = std::min(cutoff, 1400.0f) * (0.6f + 0.4f * (float) std::sin(twoPi * 0.08 * age + 1.0));   // slow breathing
        else if (kind == Instrument::neonBrass)   // swells open like a brass section, then settles
        {
            cutoff = jlimit(400.0f, 9000.0f, cutoff) * (0.15f + 0.85f * (1.0f - (float) std::exp(-age * 4.0)))
                   * (0.7f + 0.3f * (float) std::exp(-age * 0.8));
            q = 1.1f + 1.2f * tone;
        }
        else if (kind == Instrument::chromeBass)
        {
            cutoff *= 0.6f + 2.5f * (float) std::exp(-age * (6.0 + 6.0 * (1.0 - decay)));
            q = 1.8f + 2.0f * tone;
        }
        else if (kind == Instrument::megacity)
        {
            cutoff = jlimit(200.0f, 1800.0f, cutoff) * (0.55f + 0.45f * (0.5f + 0.5f * (float) std::sin(twoPi * 0.07 * age - 1.2)));
            q = 1.6f;
        }
        else if (kind == Instrument::analogBrass)   // the classic "bwah": opens past its resting point, then settles
        {
            cutoff = jlimit(500.0f, 9000.0f, cutoff) * (0.2f + 1.1f * (1.0f - (float) std::exp(-age * 16.0)) * (0.55f + 0.45f * (float) std::exp(-age * 3.0)));
            q = 1.2f + 1.0f * tone;
        }
        else if (kind == Instrument::brassStab)
        {
            cutoff = jlimit(600.0f, 10000.0f, cutoff) * (0.2f + 1.3f * (float) std::exp(-age * (6.0 + 6.0 * (1.0 - decay))));
            q = 1.5f;
        }
        else if (kind == Instrument::braam)
        {
            cutoff = jlimit(250.0f, 3500.0f, cutoff) * (0.2f + 0.8f * (1.0f - (float) std::exp(-age * 3.0)));
            q = 1.4f + 1.0f * tone;
        }
        else if (kind == Instrument::softBrass)
            cutoff = jlimit(300.0f, 2600.0f, cutoff) * (0.3f + 0.7f * (1.0f - (float) std::exp(-age * 4.0)));
        else if (kind == Instrument::laserBrass)
        {
            cutoff = jlimit(600.0f, 8000.0f, cutoff) * (0.5f + 1.0f * (float) std::exp(-age * 5.0));
            q = 3.0f + 2.0f * tone;
        }
        else if (kind == Instrument::airRaid)
            cutoff = jlimit(900.0f, 6000.0f, cutoff);
        else if (kind == Instrument::bloom)   // starts nearly closed and opens up; a longer "decay" opens more slowly
            cutoff = jlimit(400.0f, 7000.0f, cutoff) * (0.12f + 0.88f * (1.0f - (float) std::exp(-age * (0.5 + 1.8 * (1.0 - decay)))));
        else if (kind == Instrument::darkPad)
            cutoff = std::min(cutoff, 1100.0f);
        else if (kind == Instrument::choirPad)
            cutoff = jlimit(500.0f, 2600.0f, cutoff) * (0.8f + 0.2f * (float) std::sin(twoPi * 0.2 * age));
        else if (kind == Instrument::airPad)
            cutoff = jlimit(300.0f, 6000.0f, (float) baseFreq * 3.0f * (0.7f + 0.6f * tone)) * (0.85f + 0.15f * (float) std::sin(twoPi * 0.15 * age));
        else if (kind == Instrument::tapePad)
            cutoff = jlimit(300.0f, 2800.0f, cutoff);
        else if (kind == Instrument::frozen)
            cutoff = jlimit(400.0f, 2400.0f, cutoff) * (0.55f + 0.45f * (0.5f + 0.5f * (float) std::sin(twoPi * 0.1 * age)));
        else if (kind == Instrument::whiteNoise || kind == Instrument::pinkNoise || kind == Instrument::brownNoise || kind == Instrument::crackle)
            cutoff = 400.0f * std::pow(45.0f, tone);
        else if (kind == Instrument::waves)
            cutoff = jlimit(150.0f, 4000.0f, 300.0f * std::pow(14.0f, tone)) * (0.6f + 0.4f * (float) std::sin(twoPi * lfo - 1.2));
        else if (kind == Instrument::wind)
        {
            cutoff = jlimit(150.0f, 9000.0f, (float) baseFreq * 2.0f * (1.0f + 0.5f * extra(1) * (float) std::sin(twoPi * lfo)));
            q = (2.5f + 4.0f * tone) * std::pow(4.0f, 2.0f * extra(2) - 1.0f);
        }
        else if (kind == Instrument::steam)
            cutoff = 2500.0f + 9000.0f * tone;
        else if (kind == Instrument::bowed)
            cutoff = std::min(cutoff, 5000.0f) * (0.4f + 0.6f * (1.0f - (float) std::exp(-age * 1.5)));
        filter.setCutoffFrequency(jlimit(40.0f, highest, cutoff));
        filter.setResonance(q);
    }
    if (kind == Instrument::whiteNoise || kind == Instrument::pinkNoise || kind == Instrument::brownNoise)
    {
        band.setCutoffFrequency(jlimit(40.0f, highest, extras::noiseHz(extra(0))));
        band.setResonance(0.6f + 5.0f * extra(1));
    }

    for (int i = 0; i < num; ++i)
    {
        float s = nextSample(tone);
        if (filtered)
            s = filter.processSample(s);
        else if (kind == Instrument::pluck || kind == Instrument::harp || kind == Instrument::pluckBass)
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

}
