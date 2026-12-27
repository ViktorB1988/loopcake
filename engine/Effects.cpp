#include "Effects.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include "DelayTimes.h"
#include "Smoothed.h"

// The reverb, chorus and compressor are ports of the JUCE 8 classes juce::Reverb, juce::dsp::Chorus and
// juce::dsp::Compressor (with the parts they rely on), reduced to what Loopcake uses, so that the sound
// stays sample-identical to the version that still used JUCE.
namespace engine
{
namespace
{
    constexpr int maxChunk = 2048;
    constexpr float twoPiF = 6.28318530717958647692f;
    constexpr float piF = 3.14159265358979323846f;

    template <typename T> T jlimit(T lo, T hi, T v) { return v < lo ? lo : (hi < v ? hi : v); }

    // ------------------------------------------------------------------ delay
    // Tempo-synced stereo delay with feedback. The delay time glides when it changes.
    class DelayEffect : public Effect
    {
    public:
        void clearTail() override { for (auto& b : buf) std::fill(b.begin(), b.end(), 0.0f); }

        void prepare(double sr) override
        {
            sampleRate = sr;
            size = (int) (sr * 4.0) + 4;   // 4 s covers a half note down to 40 bpm
            for (auto& b : buf) b.assign((size_t) size, 0.0f);
            writePos = 0;
            current = -1.0f;
        }

        void process(AudioView& buffer, double bpm) override
        {
            const int n = buffer.numSamples;
            const int channels = std::min(2, buffer.numChannels);
            const float target = (float) jlimit(2.0, (double) size - 4.0,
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
                    float* data = buffer.channel[c];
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

    // ------------------------------------------------------------------ reverb (Freeverb, from juce::Reverb)
    class Freeverb
    {
    public:
        struct Parameters
        {
            float roomSize = 0.5f, damping = 0.5f, wetLevel = 0.33f, dryLevel = 0.4f, width = 1.0f, freezeMode = 0.0f;
        };

        Freeverb()
        {
            setParameters(Parameters());
            setSampleRate(44100.0);
        }

        void setParameters(const Parameters& newParams)
        {
            const float wetScaleFactor = 3.0f;
            const float dryScaleFactor = 2.0f;
            const float wet = newParams.wetLevel * wetScaleFactor;
            dryGain.setTarget(newParams.dryLevel * dryScaleFactor);
            wetGain1.setTarget(0.5f * wet * (1.0f + newParams.width));
            wetGain2.setTarget(0.5f * wet * (1.0f - newParams.width));
            gain = isFrozen(newParams.freezeMode) ? 0.0f : 0.015f;
            parameters = newParams;
            updateDamping();
        }

        void setSampleRate(double sampleRate)
        {
            static const short combTunings[] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };   // (at 44100Hz)
            static const short allPassTunings[] = { 556, 441, 341, 225 };
            const int stereoSpread = 23;
            const int intSampleRate = (int) sampleRate;

            for (int i = 0; i < numCombs; ++i)
            {
                comb[0][i].setSize((intSampleRate * combTunings[i]) / 44100);
                comb[1][i].setSize((intSampleRate * (combTunings[i] + stereoSpread)) / 44100);
            }
            for (int i = 0; i < numAllPasses; ++i)
            {
                allPass[0][i].setSize((intSampleRate * allPassTunings[i]) / 44100);
                allPass[1][i].setSize((intSampleRate * (allPassTunings[i] + stereoSpread)) / 44100);
            }

            const double smoothTime = 0.01;
            damping.reset(sampleRate, smoothTime);
            feedback.reset(sampleRate, smoothTime);
            dryGain.reset(sampleRate, smoothTime);
            wetGain1.reset(sampleRate, smoothTime);
            wetGain2.reset(sampleRate, smoothTime);
        }

        void reset()
        {
            for (int j = 0; j < numChannels; ++j)
            {
                for (int i = 0; i < numCombs; ++i) comb[j][i].clear();
                for (int i = 0; i < numAllPasses; ++i) allPass[j][i].clear();
            }
        }

        void processStereo(float* left, float* right, int numSamples)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float input = (left[i] + right[i]) * gain;
                float outL = 0, outR = 0;

                const float damp = damping.next();
                const float feedbck = feedback.next();

                for (int j = 0; j < numCombs; ++j)   // accumulate the comb filters in parallel
                {
                    outL += comb[0][j].process(input, damp, feedbck);
                    outR += comb[1][j].process(input, damp, feedbck);
                }
                for (int j = 0; j < numAllPasses; ++j)   // run the allpass filters in series
                {
                    outL = allPass[0][j].process(outL);
                    outR = allPass[1][j].process(outR);
                }

                const float dry = dryGain.next();
                const float wet1 = wetGain1.next();
                const float wet2 = wetGain2.next();

                left[i]  = outL * wet1 + outR * wet2 + left[i]  * dry;
                right[i] = outR * wet1 + outL * wet2 + right[i] * dry;
            }
        }

        void processMono(float* samples, int numSamples)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float input = samples[i] * gain;
                float output = 0;

                const float damp = damping.next();
                const float feedbck = feedback.next();

                for (int j = 0; j < numCombs; ++j)
                    output += comb[0][j].process(input, damp, feedbck);
                for (int j = 0; j < numAllPasses; ++j)
                    output = allPass[0][j].process(output);

                const float dry = dryGain.next();
                const float wet1 = wetGain1.next();

                samples[i] = output * wet1 + samples[i] * dry;
            }
        }

    private:
        static bool isFrozen(float freezeMode) { return freezeMode >= 0.5f; }

        void updateDamping()
        {
            const float roomScaleFactor = 0.28f;
            const float roomOffset = 0.7f;
            const float dampScaleFactor = 0.4f;

            if (isFrozen(parameters.freezeMode))
            {
                damping.setTarget(0.0f);
                feedback.setTarget(1.0f);
            }
            else
            {
                damping.setTarget(parameters.damping * dampScaleFactor);
                feedback.setTarget(parameters.roomSize * roomScaleFactor + roomOffset);
            }
        }

        // x += 0.1f; x -= 0.1f is what juce does on Intel to flush denormals; it also rounds tiny values, so it stays.
        static void undenormalise(float& x) { x += 0.1f; x -= 0.1f; }

        class CombFilter
        {
        public:
            void setSize(int size)
            {
                if (size != bufferSize)
                {
                    bufferIndex = 0;
                    buffer.assign((size_t) size, 0.0f);
                    bufferSize = size;
                }
                clear();
            }

            void clear()
            {
                last = 0;
                std::fill(buffer.begin(), buffer.end(), 0.0f);
            }

            float process(float input, float damp, float feedbackLevel)
            {
                const float output = buffer[(size_t) bufferIndex];
                last = (output * (1.0f - damp)) + (last * damp);
                undenormalise(last);

                float temp = input + (last * feedbackLevel);
                undenormalise(temp);
                buffer[(size_t) bufferIndex] = temp;
                bufferIndex = (bufferIndex + 1) % bufferSize;
                return output;
            }

        private:
            std::vector<float> buffer;
            int bufferSize = 0, bufferIndex = 0;
            float last = 0.0f;
        };

        class AllPassFilter
        {
        public:
            void setSize(int size)
            {
                if (size != bufferSize)
                {
                    bufferIndex = 0;
                    buffer.assign((size_t) size, 0.0f);
                    bufferSize = size;
                }
                clear();
            }

            void clear() { std::fill(buffer.begin(), buffer.end(), 0.0f); }

            float process(float input)
            {
                const float bufferedValue = buffer[(size_t) bufferIndex];
                float temp = input + (bufferedValue * 0.5f);
                undenormalise(temp);
                buffer[(size_t) bufferIndex] = temp;
                bufferIndex = (bufferIndex + 1) % bufferSize;
                return bufferedValue - input;
            }

        private:
            std::vector<float> buffer;
            int bufferSize = 0, bufferIndex = 0;
        };

        enum { numCombs = 8, numAllPasses = 4, numChannels = 2 };

        Parameters parameters;
        float gain = 0.0f;
        CombFilter comb[numChannels][numCombs];
        AllPassFilter allPass[numChannels][numAllPasses];
        Smoothed damping, feedback, dryGain, wetGain1, wetGain2;
    };

    class ReverbEffect : public Effect
    {
    public:
        void clearTail() override { reverb.reset(); }
        void prepare(double sr) override { reverb.setSampleRate(sr); reverb.reset(); }

        void process(AudioView& buffer, double) override
        {
            const float mix = p[2].load();
            Freeverb::Parameters params;
            params.roomSize = p[0].load();
            params.damping = p[1].load();
            params.wetLevel = mix * 0.6f;
            params.dryLevel = 1.0f - mix * 0.4f;
            params.width = 1.0f;
            params.freezeMode = 0.0f;
            reverb.setParameters(params);

            if (buffer.numChannels >= 2)
                reverb.processStereo(buffer.channel[0], buffer.channel[1], buffer.numSamples);
            else
                reverb.processMono(buffer.channel[0], buffer.numSamples);
        }

    private:
        Freeverb reverb;
    };

    // ------------------------------------------------------------------ chorus (from juce::dsp::Chorus)
    class Chorus
    {
    public:
        Chorus() { dryUpdate(); }

        void setRate(float newRateHz) { rate = newRateHz; update(); }
        void setDepth(float newDepth) { depth = newDepth; update(); }
        void setCentreDelay(float newDelayMs) { centreDelay = jlimit(1.0f, maxCentreDelayMs, newDelayMs); }
        void setFeedback(float newFeedback) { feedback = newFeedback; update(); }
        void setMix(float newMix) { mix = newMix; update(); }

        void prepare(double sr)
        {
            sampleRate = sr;

            const auto maxPossibleDelay = std::ceil((maximumDelayModulation * maxDepth * oscVolumeMultiplier + maxCentreDelayMs)
                                                    * sampleRate / 1000.0);
            maxDelay = (int) maxPossibleDelay;
            totalSize = std::max(4, maxDelay + 2);
            for (auto& d : lineData) d.assign((size_t) totalSize, 0.0f);

            oscSampleRate = (float) sr;   // Oscillator::prepare
            dryUpdate();
            delayTimes.assign((size_t) maxChunk, 0.0f);
            for (auto& d : dry) d.assign((size_t) maxChunk, 0.0f);
            update();
            reset();
        }

        void reset()
        {
            lastOutput[0] = lastOutput[1] = 0.0f;
            writePos[0] = writePos[1] = readPos[0] = readPos[1] = 0;
            for (auto& d : lineData) std::fill(d.begin(), d.end(), 0.0f);

            phase = 0.0f;   // osc.reset
            if (oscSampleRate > 0) oscFrequency.reset((double) oscSampleRate, 0.05);
            dryVolume.reset(sampleRate, 0.05);   // dryWet.reset
            wetVolume.reset(sampleRate, 0.05);
            oscVolume.reset(sampleRate, 0.05);
            for (auto& v : feedbackVolume) v.reset(sampleRate, 0.05);
        }

        // Processes `numSamples` (<= maxChunk) samples of two channels in place.
        void process(float* const* channels, int numChannels, int numSamples)
        {
            const int chans = std::min(2, numChannels);
            float* delaySamples = delayTimes.data();

            // low-frequency oscillator -> delay time in samples
            std::fill(delaySamples, delaySamples + numSamples, 0.0f);
            runOscillator(delaySamples, numSamples);

            if (!oscVolume.isSmoothing())
            {
                const float v = oscVolume.getTarget();
                for (int i = 0; i < numSamples; ++i) delaySamples[i] *= v;
            }
            else
                for (int i = 0; i < numSamples; ++i) delaySamples[i] *= oscVolume.next();

            for (int i = 0; i < numSamples; ++i)
            {
                auto lfo = std::max(1.0f, maximumDelayModulation * delaySamples[i] + centreDelay);
                delaySamples[i] = (float) (lfo * sampleRate / 1000.0);
            }

            for (int c = 0; c < chans; ++c)   // the dry signal for the mix
                std::copy(channels[c], channels[c] + numSamples, dry[c].begin());

            for (int c = 0; c < chans; ++c)
            {
                float* samples = channels[c];
                for (int i = 0; i < numSamples; ++i)
                {
                    auto input = samples[i];
                    auto output = input - lastOutput[c];

                    pushSample(c, output);
                    setDelay(delaySamples[i]);
                    output = popSample(c);

                    samples[i] = output;
                    lastOutput[c] = output * feedbackVolume[c].next();
                }
            }

            // wet * wetVolume + dry * dryVolume
            multiplyBy(channels, chans, numSamples, wetVolume);
            float* dryPtr[2] = { dry[0].data(), dry[1].data() };
            multiplyBy(dryPtr, chans, numSamples, dryVolume);
            for (int c = 0; c < chans; ++c)
                for (int i = 0; i < numSamples; ++i)
                    channels[c][i] += dryPtr[c][i];
        }

    private:
        static void multiplyBy(float* const* data, int chans, int n, Smoothed& v)
        {
            if (!v.isSmoothing())
            {
                const float t = v.getTarget();
                for (int c = 0; c < chans; ++c)
                    for (int i = 0; i < n; ++i) data[c][i] *= t;
            }
            else
                for (int i = 0; i < n; ++i)
                {
                    const float scaler = v.next();
                    for (int c = 0; c < chans; ++c) data[c][i] *= scaler;
                }
        }

        void update()
        {
            oscFrequency.setTarget(rate);                 // osc.setFrequency
            oscVolume.setTarget(depth * oscVolumeMultiplier);
            mixTarget(mix);                               // dryWet.setWetMixProportion
            for (auto& vol : feedbackVolume) vol.setTarget(feedback);
        }

        void dryUpdate() { mixTarget(mix); }

        void mixTarget(float m)
        {
            m = jlimit(0.0f, 1.0f, m);
            dryVolume.setTarget(1.0f - m);   // linear mixing rule
            wetVolume.setTarget(m);
        }

        // juce::dsp::Oscillator<float> with a sine generator, adding into `dst`
        void runOscillator(float* dst, int len)
        {
            const float baseIncrement = twoPiF / oscSampleRate;

            if (oscFrequency.isSmoothing())
            {
                for (int i = 0; i < len; ++i)
                {
                    const float v = advance(phase, baseIncrement * oscFrequency.next()) - piF;
                    dst[i] += std::sin(v);
                }
            }
            else
            {
                const float freq = baseIncrement * oscFrequency.next();
                float p = phase;
                for (int i = 0; i < len; ++i)
                    dst[i] += std::sin(advance(p, freq) - piF);
                phase = p;
            }
        }

        static float advance(float& phase, float increment)   // juce::dsp::Phase<float>::advance
        {
            auto last = phase;
            auto next = last + increment;
            while (next >= twoPiF)
                next -= twoPiF;
            phase = next;
            return last;
        }

        // juce::dsp::DelayLine<float, Linear>
        void setDelay(float newDelayInSamples)
        {
            auto upperLimit = (float) maxDelay;
            delay = jlimit(0.0f, upperLimit, newDelayInSamples);
            delayInt = (int) std::floor(delay);
            delayFrac = delay - (float) delayInt;
        }

        void pushSample(int c, float sample)
        {
            lineData[c][(size_t) writePos[c]] = sample;
            writePos[c] = (writePos[c] + totalSize - 1) % totalSize;
        }

        float popSample(int c)
        {
            auto index1 = readPos[c] + delayInt;
            auto index2 = index1 + 1;
            if (index2 >= totalSize)
            {
                index1 %= totalSize;
                index2 %= totalSize;
            }
            auto value1 = lineData[c][(size_t) index1];
            auto value2 = lineData[c][(size_t) index2];
            const float result = value1 + delayFrac * (value2 - value1);
            readPos[c] = (readPos[c] + totalSize - 1) % totalSize;
            return result;
        }

        static constexpr float maxDepth = 1.0f, maxCentreDelayMs = 100.0f, oscVolumeMultiplier = 0.5f, maximumDelayModulation = 20.0f;

        double sampleRate = 44100.0;
        float rate = 1.0f, depth = 0.25f, feedback = 0.0f, mix = 0.5f, centreDelay = 7.0f;

        Smoothed oscFrequency { 440.0f }, oscVolume, dryVolume, wetVolume;
        Smoothed feedbackVolume[2];
        float oscSampleRate = 48000.0f, phase = 0.0f;
        float lastOutput[2] { 0.0f, 0.0f };

        std::vector<float> lineData[2], delayTimes, dry[2] {};
        int maxDelay = 0, totalSize = 4, writePos[2] {}, readPos[2] {}, delayInt = 0;
        float delay = 0.0f, delayFrac = 0.0f;
    };

    class ChorusEffect : public Effect
    {
    public:
        void clearTail() override { chorus.reset(); }
        void prepare(double sr) override
        {
            chorus.prepare(sr);
            chorus.setCentreDelay(7.0f);
            chorus.setFeedback(0.0f);
            chorus.reset();
        }

        void process(AudioView& buffer, double) override
        {
            chorus.setRate(0.1f + p[0].load() * 4.0f);
            chorus.setDepth(p[1].load());
            chorus.setMix(p[2].load());

            for (int pos = 0; pos < buffer.numSamples; pos += maxChunk)
            {
                float* ch[2] = { buffer.channel[0] + pos, buffer.numChannels > 1 ? buffer.channel[1] + pos : nullptr };
                chorus.process(ch, buffer.numChannels, std::min(maxChunk, buffer.numSamples - pos));
            }
        }

    private:
        Chorus chorus;
    };

    // ------------------------------------------------------------------ distortion
    // The clipping is worked out at four times the sample rate and filtered back down: done at the plain rate, the
    // overtones of high notes that do not fit fold back as false tones, a harsh ringing beside the note.
    // High notes are also driven much less than low ones (from about 300 Hz upwards): clipped as hard, two of them,
    // or detuned saws, make extra tones that sound rough; low notes keep their grit.
    class DistortionEffect : public Effect
    {
    public:
        void prepare(double sr) override
        {
            sampleRate = sr;
            // A low pass just under half the plain rate (windowed sinc), used both ways.
            float sum = 0.0f;
            for (int i = 0; i < taps; ++i)
            {
                const float x = (float) (i - taps / 2), cutoff = 0.45f / (float) over;
                const float sinc = x == 0.0f ? 2.0f * cutoff : std::sin(twoPiF * cutoff * x) / (piF * x);
                h[i] = sinc * (0.54f - 0.46f * std::cos(twoPiF * (float) i / (float) (taps - 1)));
                sum += h[i];
            }
            for (float& v : h) v /= sum;
            clearTail();
        }

        void clearTail() override
        {
            for (auto& c : channels) c = {};
        }

        void process(AudioView& buffer, double) override
        {
            const float drive = 1.0f + p[0].load() * 30.0f;
            const float toneHz = 600.0f * std::pow(20.0f, p[1].load());   // 600 Hz .. 12 kHz
            const float a = 1.0f - std::exp(-twoPiF * toneHz / (float) sampleRate);
            const float mix = p[2].load();
            const float lowA = 1.0f - std::exp(-twoPiF * 300.0f / (float) (sampleRate * over));
            const float highShare = (1.0f + (drive - 1.0f) * 0.1f) / drive;   // of the drive, what high notes get

            for (int c = 0; c < std::min(2, buffer.numChannels); ++c)
            {
                float* data = buffer.channel[c];
                Channel& s = channels[c];
                for (int i = 0; i < buffer.numSamples; ++i)
                {
                    s.at = (s.at + 1) % span;
                    s.in[s.at] = data[i];
                    float wet = 0.0f;
                    for (int phase = 0; phase < over; ++phase)
                    {
                        float up = 0.0f;   // one of the samples between
                        for (int k = phase, j = s.at; k < taps; k += over, j = j == 0 ? span - 1 : j - 1)
                            up += h[k] * s.in[j];
                        s.shapedAt = (s.shapedAt + 1) % taps;
                        const float x = up * (float) over;
                        s.low += lowA * (x - s.low);
                        s.shaped[s.shapedAt] = std::tanh((s.low + highShare * (x - s.low)) * drive) * 0.8f;
                        if (phase == 0)   // back to the plain rate
                            for (int k = 0, j = s.shapedAt; k < taps; ++k, j = j == 0 ? taps - 1 : j - 1)
                                wet += h[k] * s.shaped[j];
                    }
                    s.lp += a * (wet - s.lp);
                    // (the dry signal waits as long as the filters take, or mixing the two would comb)
                    data[i] = s.in[(s.at + span - delay) % span] * (1.0f - mix) + s.lp * mix;
                }
            }
        }

    private:
        static constexpr int over = 4, taps = 65, delay = (taps - 1) / over, span = delay + 1;
        struct Channel
        {
            float in[span] {}, shaped[taps] {};
            int at = 0, shapedAt = 0;
            float lp = 0.0f, low = 0.0f;
        };
        double sampleRate = 44100.0;
        float h[taps] {};
        Channel channels[2];
    };

    // ------------------------------------------------------------------ compressor (from juce::dsp::Compressor)
    class CompressorEffect : public Effect
    {
    public:
        CompressorEffect() { update(); }

        void prepare(double sr) override
        {
            sampleRate = sr;
            expFactor = -2.0 * 3.14159265358979323846 * 1000.0 / sampleRate;   // BallisticsFilter::prepare
            setAttackTime(attackTimeF);
            setReleaseTime(releaseTimeF);
            yold[0] = yold[1] = 0.0f;
            update();
            yold[0] = yold[1] = 0.0f;
            setAttack(5.0f);
            setRelease(120.0f);
            yold[0] = yold[1] = 0.0f;
        }

        void process(AudioView& buffer, double) override
        {
            setThreshold(-40.0f + p[0].load() * 40.0f);
            setRatio(1.0f + p[1].load() * 11.0f);

            const int chans = std::min(2, buffer.numChannels);
            for (int c = 0; c < chans; ++c)
                for (int i = 0; i < buffer.numSamples; ++i)
                    buffer.channel[c][i] = processSample(c, buffer.channel[c][i]);

            const float db = p[2].load() * 12.0f;
            const float g = db > -100.0f ? std::pow(10.0f, db * 0.05f) : 0.0f;   // Decibels::decibelsToGain
            if (g != 1.0f)
                for (int c = 0; c < buffer.numChannels; ++c)
                    for (int i = 0; i < buffer.numSamples; ++i)
                        buffer.channel[c][i] *= g;
        }

    private:
        void setThreshold(float v) { thresholddB = v; update(); }
        void setRatio(float v) { ratio = v; update(); }
        void setAttack(float v) { attackTime = v; update(); }
        void setRelease(float v) { releaseTime = v; update(); }

        void update()
        {
            threshold = thresholddB > -200.0f ? std::pow(10.0f, thresholddB * 0.05f) : 0.0f;
            thresholdInverse = 1.0f / threshold;
            ratioInverse = 1.0f / ratio;
            setAttackTime(attackTime);
            setReleaseTime(releaseTime);
        }

        void setAttackTime(float ms) { attackTimeF = ms; cteAT = limitedCte(ms); }
        void setReleaseTime(float ms) { releaseTimeF = ms; cteRL = limitedCte(ms); }
        float limitedCte(float timeMs) const { return timeMs < 1.0e-3f ? 0.0f : (float) std::exp(expFactor / timeMs); }

        float processSample(int channel, float x)
        {
            // envelope follower with attack / release ballistics (peak detection)
            float level = std::abs(x);
            float cte = level > yold[channel] ? cteAT : cteRL;
            float env = level + cte * (yold[channel] - level);
            yold[channel] = env;

            auto gain = (env < threshold) ? 1.0f : std::pow(env * thresholdInverse, ratioInverse - 1.0f);
            return gain * x;
        }

        double sampleRate = 44100.0, expFactor = -0.142;
        float threshold = 1.0f, thresholdInverse = 1.0f, ratioInverse = 1.0f;
        float thresholddB = 0.0f, ratio = 1.0f, attackTime = 1.0f, releaseTime = 100.0f;
        float attackTimeF = 1.0f, releaseTimeF = 100.0f, cteAT = 0.0f, cteRL = 0.0f;
        float yold[2] { 0.0f, 0.0f };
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
}
