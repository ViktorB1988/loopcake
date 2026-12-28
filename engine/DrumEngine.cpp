#include "DrumEngine.h"
#include <algorithm>
#include <cmath>

namespace engine
{
namespace { constexpr float twoPiF = 6.28318530717958647692f; }

void DrumEngine::allNotesOff()
{
    for (auto& v : voices)   // fade out over a few ms instead of cutting (a cut while a drum rings is a click)
        if (v.active)
            v.dying = true;
}

void DrumEngine::hardOff()
{
    for (auto& v : voices)
        v.active = false;
}

void DrumEngine::trigger(int pitch, float velocity, std::uint64_t tone)
{
    const int type = drumIndex(pitch);

    DrumSound sound = drumkit::get(type);
    applyDrumTone(tone, sound);
    if (sound.base == 4 || sound.base == 22)   // closed and pedal hat choke the open hat
        for (auto& v : voices)
            if (v.active && v.sound.base == 5)
                v.active = false;

    // Retrigger the same pad's voice if it is still ringing, else a free voice, else the oldest.
    for (auto& v : voices)
        if (v.active && !v.dying && v.type == type) v.dying = true;   // the old sound fades out over a few ms
    Voice* chosen = nullptr;
    {
        for (auto& v : voices)
            if (!v.active) { chosen = &v; break; }
    }
    if (chosen == nullptr)
    {
        chosen = &voices[0];
        for (auto& v : voices)
            if (v.order < chosen->order) chosen = &v;
    }

    *chosen = Voice();
    chosen->active = true;
    chosen->type = type;
    chosen->sound = sound;
    chosen->ratio = std::pow(2.0f, sound.tune / 12.0f);
    chosen->vel = velocity;
    chosen->order = ++counter;
}

float DrumEngine::tick(Voice& v, float d)
{
    const float sr = (float) sampleRate;
    const float t = (float) (v.age / sampleRate);
    v.age += 1.0;

    auto hp = [&](float a) { const float n = noise(); v.lp += std::min(0.95f, a * v.ratio) * (n - v.lp); return n - v.lp; };
    auto sine = [&](double& ph, float f)
    {
        ph += f * v.ratio / sr;
        ph -= std::floor(ph);
        return std::sin(twoPiF * (float) ph);
    };
    auto square = [&](double& ph, float f) { return sine(ph, f) > 0.0f ? 1.0f : -1.0f; };

    float s = 0.0f, len = 0.5f;
    switch (v.sound.base)
    {
        case 0:   // kick
            s = sine(v.phase, 45.0f + 110.0f * std::exp(-t * 30.0f)) * std::exp(-t / (0.22f * d))
                + noise() * 0.25f * std::exp(-t * 500.0f);
            len = 1.1f;
            break;
        case 1:   // snare
            s = 0.5f * sine(v.phase, 185.0f) * std::exp(-t / 0.07f) + 0.9f * hp(0.25f) * std::exp(-t / (0.13f * d));
            len = 0.7f;
            break;
        case 2:   // rim
            s = 0.6f * sine(v.phase, 1700.0f) * std::exp(-t / 0.01f) + 0.5f * noise() * std::exp(-t / 0.015f);
            len = 0.1f;
            break;
        case 3:   // clap: three quick noise bursts and a tail
        {
            float e = 0.0f;
            for (float b : { 0.0f, 0.011f, 0.022f })
                if (t >= b) e += std::exp(-(t - b) / 0.004f);
            e = e * 0.4f + (t > 0.03f ? std::exp(-(t - 0.03f) / (0.08f * d)) : 0.0f);
            s = hp(0.35f) * e;
            len = 0.6f;
            break;
        }
        case 4:   // closed hat
            s = hp(0.6f) * std::exp(-t / (0.03f * d));
            len = 0.2f;
            break;
        case 5:   // open hat
            s = hp(0.6f) * std::exp(-t / (0.22f * d));
            len = 1.2f;
            break;
        case 6:   // low tom
            s = sine(v.phase, 90.0f + 60.0f * std::exp(-t * 18.0f)) * std::exp(-t / (0.25f * d));
            len = 1.3f;
            break;
        case 7:   // mid tom
            s = sine(v.phase, 130.0f + 80.0f * std::exp(-t * 18.0f)) * std::exp(-t / (0.22f * d));
            len = 1.1f;
            break;
        case 8:   // high tom
            s = sine(v.phase, 190.0f + 110.0f * std::exp(-t * 18.0f)) * std::exp(-t / (0.18f * d));
            len = 0.9f;
            break;
        case 9:   // crash
            s = 0.7f * hp(0.5f) * std::exp(-t / (0.8f * d));
            len = 4.0f;
            break;
        case 10:  // ride
            s = (0.4f * hp(0.6f) + 0.2f * sine(v.phase, 3340.0f)) * std::exp(-t / (0.45f * d));
            len = 2.5f;
            break;
        case 11:  // cowbell
            s = 0.3f * (square(v.phase, 540.0f) + square(v.phase2, 800.0f)) * std::exp(-t / (0.1f * d));
            len = 0.6f;
            break;
        case 12:  // 808 kick
        {
            const float x = sine(v.phase, 38.0f + 70.0f * std::exp(-t * 14.0f)) * std::exp(-t / (0.6f * d));
            s = std::tanh(x * 1.6f);
            len = 3.0f;
            break;
        }
        case 13:  // tight snare
            s = 0.6f * sine(v.phase, 220.0f + 60.0f * std::exp(-t * 40.0f)) * std::exp(-t / 0.04f)
                + hp(0.3f) * std::exp(-t / (0.07f * d));
            len = 0.5f;
            break;
        case 14:  // conga
            s = sine(v.phase, 330.0f + 120.0f * std::exp(-t * 35.0f)) * std::exp(-t / (0.12f * d));
            len = 0.7f;
            break;
        case 16:  // punchy kick: a quick, high drop
            s = sine(v.phase, 55.0f + 200.0f * std::exp(-t * 55.0f)) * std::exp(-t / (0.13f * d))
                + noise() * 0.35f * std::exp(-t * 700.0f);
            len = 0.7f;
            break;
        case 17:  // sub kick: very low and soft
            s = sine(v.phase, 32.0f + 30.0f * std::exp(-t * 9.0f)) * (1.0f - std::exp(-t * 500.0f)) * std::exp(-t / (0.5f * d));
            len = 2.5f;
            break;
        case 18:  // hard kick: overdriven
            s = 0.85f * std::tanh(5.0f * sine(v.phase, 48.0f + 140.0f * std::exp(-t * 28.0f)) * std::exp(-t / (0.25f * d)));
            len = 1.1f;
            break;
        case 19:  // brush snare: a soft swish
            s = 0.7f * hp(0.15f) * (1.0f - std::exp(-t * 90.0f)) * std::exp(-t / (0.16f * d));
            len = 0.8f;
            break;
        case 20:  // 808 snare: two tones and a little noise
            s = 0.45f * (sine(v.phase, 180.0f) + sine(v.phase2, 330.0f)) * std::exp(-t / 0.09f) + 0.6f * hp(0.45f) * std::exp(-t / (0.09f * d));
            len = 0.6f;
            break;
        case 21:  // finger snap
            s = hp(0.2f) * (std::exp(-t / 0.002f) + (t > 0.012f ? 1.2f * std::exp(-(t - 0.012f) / (0.025f * d)) : 0.0f));
            len = 0.2f;
            break;
        case 22:  // pedal hat: short and dull
            s = 0.7f * hp(0.4f) * std::exp(-t / (0.018f * d));
            len = 0.12f;
            break;
        case 23:  // 808 hat: metallic squares
            s = (0.18f * (square(v.phase, 3150.0f) * square(v.phase2, 4700.0f)) + 0.5f * hp(0.75f)) * std::exp(-t / (0.06f * d));
            len = 0.35f;
            break;
        case 24:  // splash: a small, quick cymbal
            s = 0.7f * hp(0.65f) * std::exp(-t / (0.25f * d));
            len = 1.3f;
            break;
        case 25:  // china: trashy
            s = (0.5f * hp(0.3f) + 0.22f * square(v.phase, 420.0f) * square(v.phase2, 1130.0f)) * std::exp(-t / (0.4f * d));
            len = 2.0f;
            break;
        case 26:  // ride bell
            s = (0.35f * sine(v.phase, 1050.0f) + 0.25f * sine(v.phase2, 2760.0f) + 0.12f * hp(0.7f)) * std::exp(-t / (0.5f * d));
            len = 2.5f;
            break;
        case 27:  // tambourine: jingles that shake
            s = 0.8f * hp(0.8f) * (0.6f + 0.4f * std::sin(twoPiF * 38.0f * t)) * std::exp(-t / (0.11f * d));
            len = 0.6f;
            break;
        case 28:  // clave
            s = 0.7f * sine(v.phase, 2500.0f) * std::exp(-t / (0.035f * d));
            len = 0.25f;
            break;
        case 29:  // woodblock
            s = (0.6f * sine(v.phase, 850.0f) + 0.3f * sine(v.phase2, 1330.0f)) * std::exp(-t / (0.03f * d));
            len = 0.2f;
            break;
        case 30:  // bongo
            s = sine(v.phase, 480.0f + 160.0f * std::exp(-t * 60.0f)) * std::exp(-t / (0.07f * d));
            len = 0.4f;
            break;
        case 31:  // triangle
            s = (0.3f * sine(v.phase, 4200.0f) + 0.2f * sine(v.phase2, 6300.0f)) * std::exp(-t / (0.6f * d));
            len = 3.0f;
            break;
        default:  // shaker
            s = hp(0.5f) * (1.0f - std::exp(-t * 300.0f)) * std::exp(-t / (0.05f * d));
            len = 0.35f;
            break;
    }

    if (v.sound.click > 0.0f)
        s += v.sound.click * 0.7f * noise() * std::exp(-t * 350.0f);
    if (v.sound.bright < 0.999f)   // 150 Hz .. open
    {
        const float f = 150.0f * std::pow(130.0f, v.sound.bright);
        v.soft += (1.0f - std::exp(-twoPiF * f / sr)) * (s - v.soft);
        s = v.soft;
    }
    s *= v.sound.level;

    if (t > len * d)
        v.active = false;
    if (v.dying)
    {
        v.fade -= 1.0f / (0.004f * sr);
        if (v.fade <= 0.0f) { v.active = false; return 0.0f; }
        s *= v.fade;
    }
    return s * v.vel;
}

void DrumEngine::render(AudioView& buffer, const std::vector<MidiEvent>& midi, int start, int num)
{
    const float cutoff = params != nullptr ? params->cutoff.load() : 1.0f;
    const float res = params != nullptr ? params->resonance.load() : 0.5f;
    const float decay = 0.5f + res;                                           // 0.5x .. 1.5x
    const float freq = 500.0f * std::pow(40.0f, cutoff);                      // tone: 500 Hz .. 20 kHz
    const float a = 1.0f - std::exp(-twoPiF * freq / (float) sampleRate);

    size_t it = 0;
    const int channels = buffer.numChannels;

    for (int i = 0; i < num; ++i)
    {
        while (it < midi.size() && midi[it].pos <= i)
        {
            const auto& m = midi[it];
            if (m.isNoteOn())
                trigger(m.note(), (float) m.velocity() * (1.0f / 127.0f), m.tone);
            ++it;
        }

        float mix = 0.0f;
        for (auto& v : voices)
            if (v.active)
                mix += tick(v, decay * v.sound.length);

        toneState += a * (mix * 0.5f - toneState);
        for (int c = 0; c < channels; ++c)
            buffer.addSample(c, start + i, toneState);
    }
}
}
