#pragma once

#include <algorithm>
#include <cmath>

// The equalizer of a track: a low shelf, two bells and a high shelf, each with a frequency and a gain.
// Plain C++. The curve on screen is drawn from the same filter figures as the sound is made with.
struct Eq
{
    static constexpr int bands = 4;
    static constexpr float maxGain = 18.0f, lowest = 20.0f, highest = 20000.0f;

    bool on = true;
    float freq[bands] = { 100.0f, 500.0f, 2000.0f, 8000.0f };   // Hz
    float gain[bands] = { 0.0f, 0.0f, 0.0f, 0.0f };             // dB

    bool flat() const
    {
        for (float g : gain)
            if (std::abs(g) > 0.05f)
                return false;
        return true;
    }
};

// One second-order filter (the formulas of R. Bristow-Johnson's "Audio EQ Cookbook").
struct EqBiquad
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    static EqBiquad of(int band, double freq, double gainDb, double sampleRate)
    {
        const double f = std::clamp(freq, 10.0, sampleRate * 0.45);
        const double w = 2.0 * 3.14159265358979323846 * f / sampleRate, c = std::cos(w), s = std::sin(w);
        const double A = std::pow(10.0, gainDb / 40.0);
        double n0, n1, n2, d0, d1, d2;
        if (band == 1 || band == 2)   // bell
        {
            const double alpha = s / (2.0 * 0.9);
            n0 = 1.0 + alpha * A; n1 = -2.0 * c; n2 = 1.0 - alpha * A;
            d0 = 1.0 + alpha / A; d1 = -2.0 * c; d2 = 1.0 - alpha / A;
        }
        else   // shelf, low (band 0) or high (band 3)
        {
            const double k = 2.0 * std::sqrt(A) * s * 0.7071067811865476;
            const double sign = band == 0 ? 1.0 : -1.0;
            n0 = A * ((A + 1.0) - sign * (A - 1.0) * c + k);
            n1 = sign * 2.0 * A * ((A - 1.0) - sign * (A + 1.0) * c);
            n2 = A * ((A + 1.0) - sign * (A - 1.0) * c - k);
            d0 = (A + 1.0) + sign * (A - 1.0) * c + k;
            d1 = sign * -2.0 * ((A - 1.0) + sign * (A + 1.0) * c);
            d2 = (A + 1.0) + sign * (A - 1.0) * c - k;
        }
        return { n0 / d0, n1 / d0, n2 / d0, d1 / d0, d2 / d0 };
    }

    // How much louder (dB) this filter makes a tone of `freq`.
    double response(double freq, double sampleRate) const
    {
        const double w = 2.0 * 3.14159265358979323846 * freq / sampleRate;
        const double c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2.0 * w), s2 = std::sin(2.0 * w);
        const double nr = b0 + b1 * c1 + b2 * c2, ni = b1 * s1 + b2 * s2;
        const double dr = 1.0 + a1 * c1 + a2 * c2, di = a1 * s1 + a2 * s2;
        return 10.0 * std::log10(std::max(1.0e-12, (nr * nr + ni * ni) / (dr * dr + di * di)));
    }
};

// The filters of one track while it plays. Audio thread only; no allocation.
class TrackEqProcessor
{
public:
    // `channels` planar buffers of `n` samples, changed in place. A moved point glides there over a few blocks.
    void process(const Eq& eq, float* const* data, int channels, int n, double sampleRate)
    {
        const bool wanted = eq.on && ! eq.flat();
        if (! wanted && ! active)
            return;
        const double glide = std::min(1.0, (double) n / (0.02 * sampleRate));
        bool settled = true;
        for (int b = 0; b < Eq::bands; ++b)
        {
            const double target = wanted ? (double) eq.gain[b] : 0.0;
            if (! active)
                freq[b] = eq.freq[b];
            freq[b] += (eq.freq[b] - freq[b]) * glide;
            gain[b] += (target - gain[b]) * glide;
            settled = settled && std::abs(gain[b]) < 0.01;
            const auto q = EqBiquad::of(b, freq[b], gain[b], sampleRate);
            for (int ch = 0; ch < std::min(channels, maxChannels); ++ch)
            {
                double z1 = state[ch][b][0], z2 = state[ch][b][1];
                float* x = data[ch];
                for (int i = 0; i < n; ++i)
                {
                    const double in = x[i], out = q.b0 * in + z1;
                    z1 = q.b1 * in - q.a1 * out + z2;
                    z2 = q.b2 * in - q.a2 * out;
                    x[i] = (float) out;
                }
                state[ch][b][0] = std::abs(z1) < 1.0e-20 ? 0.0 : z1;
                state[ch][b][1] = std::abs(z2) < 1.0e-20 ? 0.0 : z2;
            }
        }
        active = wanted || ! settled;
        if (! active)
            reset();
    }
    void reset()
    {
        for (auto& ch : state)
            for (auto& band : ch)
                band[0] = band[1] = 0.0;
        for (auto& g : gain)
            g = 0.0;
        active = false;
    }

private:
    static constexpr int maxChannels = 2;
    double state[maxChannels][Eq::bands][2] = {};
    double freq[Eq::bands] = {}, gain[Eq::bands] = {};
    bool active = false;
};
