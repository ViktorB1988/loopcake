#include "Effects.h"
#include <juce_dsp/juce_dsp.h>
#include "EffectInfo.h"

namespace
{
    constexpr int maxChunk = 2048;

    // ------------------------------------------------------------------ delay
    // Tempo-synced stereo delay with feedback. The delay time glides when it changes.
    class DelayEffect : public Effect
    {
    public:
        void prepare(double sr) override
        {
            sampleRate = sr;
            size = (int) (sr * 4.0) + 4;   // 4 s covers a half note down to 40 bpm
            for (auto& b : buf) b.assign((size_t) size, 0.0f);
            writePos = 0;
            current = -1.0f;
        }

        void process(juce::AudioBuffer<float>& buffer, double bpm) override
        {
            const int n = buffer.getNumSamples();
            const int channels = juce::jmin(2, buffer.getNumChannels());
            const float target = (float) juce::jlimit(2.0, (double) size - 4.0,
                                                       delayBeats(delayIndex(p[0].load())) * 60.0 / bpm * sampleRate);
            const float feedback = p[1].load() * 0.9f;
            const float mix = p[2].load();
            if (current < 0.0f)
                current = target;

            for (int i = 0; i < n; ++i)
            {
                current += (target - current) * 0.0008f;
                float readPos = (float) writePos - current;
                if (readPos < 0.0f) readPos += (float) size;
                const int i0 = (int) readPos;
                const int i1 = (i0 + 1) % size;
                const float frac = readPos - (float) i0;

                for (int c = 0; c < channels; ++c)
                {
                    float* data = buffer.getWritePointer(c);
                    const float delayed = buf[c][(size_t) i0] * (1.0f - frac) + buf[c][(size_t) i1] * frac;
                    const float in = data[i];
                    buf[c][(size_t) writePos] = in + delayed * feedback;
                    data[i] = in * (1.0f - 0.5f * mix) + delayed * mix;
                }
                if (++writePos >= size)
                    writePos = 0;
            }
        }

    private:
        std::vector<float> buf[2];
        double sampleRate = 44100.0;
        int size = 1, writePos = 0;
        float current = -1.0f;
    };

    // ------------------------------------------------------------------ reverb
    class ReverbEffect : public Effect
    {
    public:
        void prepare(double sr) override { reverb.setSampleRate(sr); reverb.reset(); }

        void process(juce::AudioBuffer<float>& buffer, double) override
        {
            const float mix = p[2].load();
            juce::Reverb::Parameters params;
            params.roomSize = p[0].load();
            params.damping = p[1].load();
            params.wetLevel = mix * 0.6f;
            params.dryLevel = 1.0f - mix * 0.4f;
            params.width = 1.0f;
            params.freezeMode = 0.0f;
            reverb.setParameters(params);

            if (buffer.getNumChannels() >= 2)
                reverb.processStereo(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples());
            else
                reverb.processMono(buffer.getWritePointer(0), buffer.getNumSamples());
        }

    private:
        juce::Reverb reverb;
    };

    // ------------------------------------------------------------------ chorus
    class ChorusEffect : public Effect
    {
    public:
        void prepare(double sr) override
        {
            chorus.prepare({ sr, (juce::uint32) maxChunk, 2 });
            chorus.setCentreDelay(7.0f);
            chorus.setFeedback(0.0f);
            chorus.reset();
        }

        void process(juce::AudioBuffer<float>& buffer, double) override
        {
            chorus.setRate(0.1f + p[0].load() * 4.0f);
            chorus.setDepth(p[1].load());
            chorus.setMix(p[2].load());

            juce::dsp::AudioBlock<float> whole(buffer);
            for (size_t pos = 0; pos < whole.getNumSamples(); pos += (size_t) maxChunk)
            {
                auto block = whole.getSubBlock(pos, juce::jmin((size_t) maxChunk, whole.getNumSamples() - pos));
                chorus.process(juce::dsp::ProcessContextReplacing<float>(block));
            }
        }

    private:
        juce::dsp::Chorus<float> chorus;
    };

    // ------------------------------------------------------------------ distortion
    class DistortionEffect : public Effect
    {
    public:
        void prepare(double sr) override { sampleRate = sr; lp[0] = lp[1] = 0.0f; }

        void process(juce::AudioBuffer<float>& buffer, double) override
        {
            const float drive = 1.0f + p[0].load() * 30.0f;
            const float toneHz = 600.0f * std::pow(20.0f, p[1].load());   // 600 Hz .. 12 kHz
            const float a = 1.0f - std::exp(-juce::MathConstants<float>::twoPi * toneHz / (float) sampleRate);
            const float mix = p[2].load();

            for (int c = 0; c < juce::jmin(2, buffer.getNumChannels()); ++c)
            {
                float* data = buffer.getWritePointer(c);
                for (int i = 0; i < buffer.getNumSamples(); ++i)
                {
                    const float wet = std::tanh(data[i] * drive) * 0.8f;
                    lp[c] += a * (wet - lp[c]);
                    data[i] = data[i] * (1.0f - mix) + lp[c] * mix;
                }
            }
        }

    private:
        double sampleRate = 44100.0;
        float lp[2] { 0.0f, 0.0f };
    };

    // ------------------------------------------------------------------ compressor
    class CompressorEffect : public Effect
    {
    public:
        void prepare(double sr) override
        {
            comp.prepare({ sr, (juce::uint32) maxChunk, 2 });
            comp.setAttack(5.0f);
            comp.setRelease(120.0f);
            comp.reset();
        }

        void process(juce::AudioBuffer<float>& buffer, double) override
        {
            comp.setThreshold(-40.0f + p[0].load() * 40.0f);
            comp.setRatio(1.0f + p[1].load() * 11.0f);

            juce::dsp::AudioBlock<float> whole(buffer);
            for (size_t pos = 0; pos < whole.getNumSamples(); pos += (size_t) maxChunk)
            {
                auto block = whole.getSubBlock(pos, juce::jmin((size_t) maxChunk, whole.getNumSamples() - pos));
                comp.process(juce::dsp::ProcessContextReplacing<float>(block));
            }
            buffer.applyGain(juce::Decibels::decibelsToGain(p[2].load() * 12.0f));
        }

    private:
        juce::dsp::Compressor<float> comp;
    };
}

std::unique_ptr<Effect> makeEffect(EffectType type)
{
    switch (type)
    {
        case EffectType::delay:       return std::make_unique<DelayEffect>();
        case EffectType::reverb:      return std::make_unique<ReverbEffect>();
        case EffectType::chorus:      return std::make_unique<ChorusEffect>();
        case EffectType::distortion:  return std::make_unique<DistortionEffect>();
        case EffectType::compressor:  return std::make_unique<CompressorEffect>();
        case EffectType::none:
        case EffectType::vst:         break;
    }
    return nullptr;
}

// ---------------------------------------------------------------- VST3 effect

void PluginEffect::prepare(double sampleRate)
{
    if (plugin == nullptr)
        return;
    plugin->releaseResources();
    plugin->setRateAndBufferSizeDetails(sampleRate, maxBlock);
    plugin->prepareToPlay(sampleRate, maxBlock);
    work.setSize(juce::jmax(8, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), maxBlock);
}

void PluginEffect::process(juce::AudioBuffer<float>& buffer, double)
{
    const int n = buffer.getNumSamples();
    const int channels = buffer.getNumChannels();
    if (plugin == nullptr || n > maxBlock || work.getNumChannels() == 0)
        return;

    const int used = juce::jmax(channels, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels());
    if (used > work.getNumChannels())
        return;

    juce::AudioBuffer<float> view(work.getArrayOfWritePointers(), used, n);
    view.clear();
    for (int c = 0; c < juce::jmin(channels, used); ++c)
        view.copyFrom(c, 0, buffer, c, 0, n);

    midi.clear();
    plugin->processBlock(view, midi);

    const int outs = juce::jmax(1, plugin->getTotalNumOutputChannels());
    for (int c = 0; c < channels; ++c)
        buffer.copyFrom(c, 0, view, juce::jmin(c, outs - 1), 0, n);
}
