#pragma once

#include <cmath>

// Mono state-variable TPT filter (lowpass / bandpass / highpass). Ported from
// juce::dsp::StateVariableTPTFilter<float> (JUCE 8) so that the output stays sample-identical.
namespace engine
{
    class TptFilter
    {
    public:
        enum class Type { lowpass, bandpass, highpass };

        TptFilter() { update(); }

        void setType(Type t) { type = t; }
        void setCutoffFrequency(float hz) { cutoff = hz; update(); }
        void setResonance(float q) { resonance = q; update(); }
        void prepare(double sr) { sampleRate = sr; reset(); update(); }
        void reset() { s1 = s2 = 0.0f; }

        float processSample(float x)
        {
            auto yHP = h * (x - s1 * (g + R2) - s2);
            auto yBP = yHP * g + s1;
            s1       = yHP * g + yBP;
            auto yLP = yBP * g + s2;
            s2       = yBP * g + yLP;

            switch (type)
            {
                case Type::lowpass:  return yLP;
                case Type::bandpass: return yBP;
                case Type::highpass: return yHP;
            }
            return yLP;
        }

    private:
        void update()
        {
            g  = (float) std::tan(3.141592653589793238462643383279502884 * cutoff / sampleRate);
            R2 = (float) (1.0 / resonance);
            h  = (float) (1.0 / (1.0 + R2 * g + g * g));
        }

        Type type = Type::lowpass;
        float g = 0.0f, h = 0.0f, R2 = 0.0f, s1 = 0.0f, s2 = 0.0f;
        float cutoff = 1000.0f;
        float resonance = (float) (1.0 / 1.4142135623730951);
        double sampleRate = 44100.0;
    };
}
