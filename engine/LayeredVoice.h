#pragma once

#include <algorithm>
#include <cmath>
#include <utility>
#include "Audio.h"
#include "SynthParams.h"
#include "VoicePool.h"

// One note of a voice type V, with the track's extra sound controls around it: glide, a pitch LFO, a second
// oscillator and two detuned copies (unison). With all of them off it is exactly the plain voice.
namespace engine
{
    template <typename V>
    class LayeredVoice : public VoiceBase
    {
    public:
        template <typename Owner>
        explicit LayeredVoice(const Owner& o)
            : layers { V(o), V(o), V(o), V(o) }, owner(&o), paramsOf([](const void* p) { return patchParams(*static_cast<const Owner*>(p)); }) {}

        void prepare(double rate)
        {
            setSampleRate(rate);
            for (auto& v : layers)
                v.prepare(rate);
        }

        void startNote(int midiNote, float velocity, int pitchWheel)
        {
            const SynthParams* p = paramsOf(owner);
            age = 0.0;
            lfoPhase = 0.0;
            glideFrom = 0.0;
            glideTime = 0.0;
            running = 1u;
            if (p != nullptr)
            {
                const float previous = p->lastNote.exchange((float) midiNote);
                const float glide = p->glide.load();
                if (glide > 0.0f && previous >= 0.0f)
                {
                    glideFrom = (double) previous - midiNote;   // semitones still to slide
                    glideTime = (double) glide * glide;         // up to a second
                }
                if (p->detune.load() > 0.0f)
                    running |= 2u | 4u;
                if (p->osc2Level.load() > 0.0f)
                    running |= 8u;
            }
            for (int i = 0; i < count; ++i)
                if ((running & (1u << i)) != 0)
                {
                    layers[i].note = midiNote;
                    // Without the glide: a plucked string takes its pitch here for good. The glide of the others follows
                    // while rendering.
                    layers[i].setPitchRatio(ratioOf(i, p, 0.0));
                    layers[i].startNote(midiNote, velocity, pitchWheel);
                }
        }

        void stopNote(bool allowTailOff)
        {
            for (int i = 0; i < count; ++i)
                if ((running & (1u << i)) != 0)
                    layers[i].stopNote(allowTailOff);
            if (! allowTailOff || ! anySounding())
                clearCurrentNote();
        }

        void capRelease(float seconds)
        {
            for (auto& v : layers)
                v.capRelease(seconds);
        }

        void pitchWheelMoved(int value)
        {
            for (auto& v : layers)
                v.pitchWheelMoved(value);
        }

        void renderNextBlock(AudioView& out, int start, int num)
        {
            if (! isVoiceActive())
                return;
            const SynthParams* p = paramsOf(owner);
            const float lfoAmount = p != nullptr ? p->lfoAmt.load() : 0.0f;
            if (running == 1u && lfoAmount <= 0.0f && age >= glideTime)
            {
                layers[0].setPitchRatio(1.0);
                layers[0].renderNextBlock(out, start, num);
                age += num / getSampleRate();
            }
            else
                for (int done = 0; done < num;)   // in short pieces, so the pitch can move
                {
                    const int n = std::min(piece, num - done);
                    renderPiece(out, start + done, n, p, lfoAmount);
                    done += n;
                }
            if (! anySounding())
                clearCurrentNote();
        }

    private:
        static constexpr int count = 4, piece = 32;   // main, unison low, unison high, second oscillator

        bool anySounding() const
        {
            for (int i = 0; i < count; ++i)
                if ((running & (1u << i)) != 0 && layers[i].isVoiceActive())
                    return true;
            return false;
        }

        double ratioOf(int layer, const SynthParams* p, double semitones) const
        {
            if (p != nullptr && (layer == 1 || layer == 2))
                semitones += (layer == 1 ? -0.3 : 0.3) * p->detune.load();   // up to 30 cents either way
            else if (p != nullptr && layer == 3)
                semitones += std::round((p->osc2Pitch.load() - 0.5f) * 48.0f) + (p->osc2Detune.load() - 0.5f);
            return semitones == 0.0 ? 1.0 : std::pow(2.0, semitones / 12.0);
        }

        void renderPiece(AudioView& out, int start, int num, const SynthParams* p, float lfoAmount)
        {
            const double sr = getSampleRate();
            double semitones = age < glideTime ? glideFrom * (1.0 - age / glideTime) : 0.0;
            if (p != nullptr && lfoAmount > 0.0f)
            {
                const double since = age - 2.0 * p->lfoDelay.load();   // the LFO sets in after the delay, fading in
                if (since > 0.0)
                {
                    lfoPhase += num * (0.1 + 11.9 * p->lfoFreq.load()) / sr;
                    semitones += 2.0 * lfoAmount * lfoAmount * std::min(1.0, since / 0.2) * std::sin(6.283185307179586 * lfoPhase);
                }
            }
            const float spread = p != nullptr ? p->spread.load() : 0.0f;
            for (int i = 0; i < count; ++i)
            {
                if ((running & (1u << i)) == 0 || ! layers[i].isVoiceActive())
                    continue;
                float left[piece] {}, right[piece] {};
                AudioView tmp;
                tmp.numChannels = 2;
                tmp.numSamples = num;
                tmp.channel[0] = left;
                tmp.channel[1] = right;
                layers[i].setPitchRatio(ratioOf(i, p, semitones));
                layers[i].renderNextBlock(tmp, 0, num);

                const float gain = i == 0 ? 1.0f : i == 3 ? (p != nullptr ? p->osc2Level.load() : 0.0f) : 0.7f;
                const float pan = i == 1 ? -spread : i == 2 ? spread : 0.0f;
                const bool stereo = out.numChannels >= 2;
                for (int s = 0; s < num; ++s)
                    for (int c = 0; c < out.numChannels; ++c)
                        out.addSample(c, start + s, left[s] * gain * (! stereo ? 1.0f : c == 0 ? 1.0f - std::max(0.0f, pan) : 1.0f + std::min(0.0f, pan)));
            }
            age += num / sr;
        }

        V layers[count];
        const void* owner;
        const SynthParams* (*paramsOf)(const void*);
        unsigned running = 1u;
        double age = 0.0, lfoPhase = 0.0, glideFrom = 0.0, glideTime = 0.0;
    };
}
