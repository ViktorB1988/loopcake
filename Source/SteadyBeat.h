#pragma once

#include <cmath>
#include <juce_core/juce_core.h>
#include "Sequencer.h"

// A steady playback position for drawing. The audio thread reports its position once per block, and under load the blocks arrive
// unevenly. So the position runs on its own clock and is only pulled gently towards the reported one
// (a jump of more than a quarter beat, e.g. a seek, snaps). Call get() once per screen refresh.
class SteadyBeat
{
public:
    // latencySeconds: how long the sound takes from the audio engine to the speakers; the position shown is that much behind.
    double get(const Sequencer& sequencer, double bpm, double latencySeconds = 0.0)
    {
        const double raw = sequencer.getSmoothPositionBeats();
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        if (!sequencer.isPlaying())
        {
            smooth = raw;
            lastMs = nowMs;
            return raw;
        }
        const double dt = juce::jlimit(0.0, 0.1, (nowMs - lastMs) * 0.001);
        lastMs = nowMs;
        smooth += dt * bpm / 60.0;
        const double err = raw - smooth;
        if (std::abs(err) > 0.25)
            smooth = raw;
        else
            smooth += err * 0.08;
        return smooth - juce::jlimit(0.0, 0.3, latencySeconds) * bpm / 60.0;
    }

private:
    double smooth = 0.0, lastMs = 0.0;
};
