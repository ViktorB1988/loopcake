#pragma once

#include "Song.h"
#include <algorithm>
#include <cmath>

namespace engine
{
    // Balance: the centre stays at full level; only the far side gets quieter.
    inline float panSide(int channel, float pan)
    {
        return channel == 0 ? std::min(1.0f, 1.0f - pan) : channel == 1 ? std::min(1.0f, 1.0f + pan) : 1.0f;
    }

    // Where a level or balance stands after this block of n samples on its way to `target`. It gets there over some
    // milliseconds: a jump once per block would be heard as crackling while a fader is dragged.
    inline float glide(float current, float target, int n, double sampleRate)
    {
        if (std::abs(target - current) < 1.0e-4f)
            return target;
        return current + (target - current) * (float) (1.0 - std::exp(-(double) n / (0.015 * sampleRate)));
    }

    struct BlockGain { float start = 1.0f, end = 1.0f, loudest = 1.0f; };

    // Track level for one block: its volume (0 when muted) times the volume line at the start and end of the block
    // (the gain is ramped across the block; `loudest` is for the level meter).
    inline BlockGain trackGain(const Track* track, float volume, bool muted, double positionSamples, int n, bool playing, double sampleRate, double bpm)
    {
        const float base = muted ? 0.0f : volume;
        BlockGain g { base, base, base };
        if (track != nullptr && !track->volumeAuto.empty())
        {
            const double spb = 60.0 / bpm * sampleRate;
            const double a0 = positionSamples / spb;
            const double a1 = playing ? (positionSamples + n) / spb : a0;
            g.start = base * autoVolumeAt(track->volumeAuto, a0);
            g.end = base * autoVolumeAt(track->volumeAuto, a1);
            g.loudest = std::max(g.start, g.end);
        }
        return g;
    }

    // Fade-out when playback stops: a short ramp to silence before the voices are cut.
    class StopFade
    {
    public:
        void begin(int samples) { left = total = std::max(1, samples); }
        void cancel() { left = 0; }
        bool active() const { return left > 0; }
        bool endsWithin(int n) const { return left > 0 && left <= n; }

        // Gain at the start and end of the next block of n samples. Returns true when the fade is over after this block.
        bool step(int n, float& startGain, float& endGain)
        {
            startGain = (float) left / (float) total;
            const int after = std::max(0, left - n);
            endGain = (float) after / (float) total;
            left = after;
            return left == 0;
        }
    private:
        int left = 0, total = 0;
    };
}
