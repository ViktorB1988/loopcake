#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace engine
{
    struct ClickTriggers
    {
        static constexpr int maxTriggers = 8;
        int pos[maxTriggers] {};          // sample position inside the block
        bool accent[maxTriggers] {};      // first beat of a bar (or first count-in click)
        int count = 0;
    };

    // Works out which clicks start inside the block [b0, b1) (in beats): the three count-in clicks before a recording
    // (always audible), or the metronome at its step (2, 1, 0.5 or 0.25 beats).
    // Returns true when the count-in has just ended (the caller then clears its count-in marker).
    inline bool computeClicks(double b0, double b1, double samplesPerBeat, int n, double countInEnd, bool metronomeOn, double step, ClickTriggers& out, double barBeats = 4.0)
    {
        auto offsetOf = [&](double beat) { return std::clamp((int) ((beat - b0) * samplesPerBeat), 0, n - 1); };
        bool countInOver = false;
        const bool counting = b0 < countInEnd;
        if (counting)
        {
            for (int k = 3; k >= 1 && out.count < ClickTriggers::maxTriggers; --k)
            {
                const double cb = countInEnd - k;
                if (cb >= b0 && cb < b1)
                {
                    out.pos[out.count] = offsetOf(cb);
                    out.accent[out.count] = (k == 3);
                    ++out.count;
                }
            }
        }
        else if (countInEnd > -1.0e8)
            countInOver = true;

        if (metronomeOn && !counting)
            for (auto b = (std::int64_t) std::ceil(b0 / step - 1.0e-9); (double) b * step < b1 && out.count < ClickTriggers::maxTriggers; ++b)
            {
                const double beat = (double) b * step;
                out.pos[out.count] = offsetOf(beat);
                out.accent[out.count] = std::fmod(beat, barBeats) < 1.0e-6;
                ++out.count;
            }
        return countInOver;
    }

    // Short decaying sine burst, higher on the first beat of a bar.
    class ClickGenerator
    {
    public:
        void trigger(bool accent) { pos = 0; freq = accent ? 1600.0 : 1000.0; }
        bool active() const { return pos >= 0; }
        float tick(double sampleRate)
        {
            const int length = (int) (0.06 * sampleRate);
            const double env = std::exp(-pos / (0.008 * sampleRate));
            const float v = (float) (std::sin(6.283185307179586 * freq * pos / sampleRate) * env * 0.3);
            if (++pos > length)
                pos = -1;
            return v;
        }
    private:
        int pos = -1;
        double freq = 1000.0;
    };
}
