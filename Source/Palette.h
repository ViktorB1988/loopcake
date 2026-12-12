#pragma once

#include <juce_graphics/juce_graphics.h>

// Loopcake colours: every track is a layer of the cake (own pastel colour), every note is a sprinkle
// (colour follows the pitch).
namespace Palette
{
    // Track colours. A track has a colour index (Track::colour); -1 means the default, which is the same for every track.
    constexpr int numSwatches = 8;
    inline juce::Colour swatch(int i)
    {
        static const juce::uint32 layers[numSwatches] = { 0xffff85bd, 0xffffb877, 0xffffe08a, 0xff8fe3b8, 0xff7fdcd8, 0xff8fc8ff, 0xffc9a0ff, 0xffff9a8f };
        return juce::Colour(layers[((i % numSwatches) + numSwatches) % numSwatches]);
    }
    inline const char* swatchName(int i)
    {
        static const char* names[numSwatches] = { "Pink", "Orange", "Yellow", "Mint", "Teal", "Blue", "Lavender", "Coral" };
        return names[((i % numSwatches) + numSwatches) % numSwatches];
    }
    inline juce::Colour trackColour(int colourIndex) { return swatch(colourIndex < 0 ? 0 : colourIndex); }

    // One colour per pitch class, so octaves share a colour and a melody reads as a pattern.
    inline juce::Colour pitchColour(int pitch)
    {
        static const juce::uint32 sprinkles[] = { 0xffff85bd, 0xffff9a8f, 0xffffb877, 0xffffd37a, 0xffffe88a, 0xffc4e88a,
                                                  0xff8fe3b8, 0xff7fdcd8, 0xff8fc8ff, 0xffa9a8ff, 0xffc9a0ff, 0xffe79cf0 };
        return juce::Colour(sprinkles[((pitch % 12) + 12) % 12]);
    }
}
