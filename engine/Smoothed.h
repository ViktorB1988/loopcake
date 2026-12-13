#pragma once

#include <cmath>
#include <limits>

// Linear value smoother. Ported from juce::SmoothedValue<float, Linear> (JUCE 8) so that the
// effects built on it stay sample-identical.
namespace engine
{
    class Smoothed
    {
    public:
        Smoothed() = default;
        explicit Smoothed(float initial) : current(initial), target(initial) {}

        void reset(double sampleRate, double rampSeconds) { reset((int) std::floor(rampSeconds * sampleRate)); }
        void reset(int numSteps) { stepsToTarget = numSteps; setCurrentAndTarget(target); }

        void setCurrentAndTarget(float v) { target = current = v; countdown = 0; }

        void setTarget(float v)
        {
            if (approximatelyEqual(v, target))
                return;
            if (stepsToTarget <= 0)
            {
                setCurrentAndTarget(v);
                return;
            }
            target = v;
            countdown = stepsToTarget;
            step = (target - current) / (float) countdown;
        }

        bool isSmoothing() const { return countdown > 0; }
        float getTarget() const { return target; }

        float next()
        {
            if (!isSmoothing())
                return target;
            --countdown;
            if (isSmoothing())
                current += step;
            else
                current = target;
            return current;
        }

    private:
        // juce::approximatelyEqual with its default tolerances
        static bool approximatelyEqual(float a, float b)
        {
            if (!(std::isfinite(a) && std::isfinite(b)))
                return a == b;
            const float diff = std::abs(a - b);
            return diff <= std::numeric_limits<float>::min()
                || diff <= std::numeric_limits<float>::epsilon() * std::max(std::abs(a), std::abs(b));
        }

        float current = 0.0f, target = 0.0f, step = 0.0f;
        int countdown = 0, stepsToTarget = 0;
    };
}
