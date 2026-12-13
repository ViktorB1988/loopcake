#pragma once

#include <cmath>

// A non-owning view of planar float audio (one pointer per channel). The engine renders into this,
// so it needs neither juce::AudioBuffer nor any other framework type.
namespace engine
{
    struct AudioView
    {
        static constexpr int maxChannels = 8;
        float* channel[maxChannels] {};
        int numChannels = 0;
        int numSamples = 0;

        void addSample(int c, int i, float v) { channel[c][i] += v; }
    };

    // Frequency of a MIDI note (A4 = 440 Hz), same formula as juce::MidiMessage::getMidiNoteInHertz.
    inline double noteHz(int note) { return 440.0 * std::pow(2.0, (note - 69) / 12.0); }
}
