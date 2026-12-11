#pragma once

#include <juce_graphics/juce_graphics.h>

// Loopcake colours: every track is a layer of the cake (own pastel colour), every note is a sprinkle
// (colour follows the pitch).
namespace Palette
{
    inline juce::Colour trackColour(int track)
    {
        static const juce::uint32 layers[] = { 0xffff85bd, 0xffffb877, 0xffffe08a, 0xff8fe3b8, 0xff8fc8ff, 0xffc9a0ff };
        return juce::Colour(layers[((track % 6) + 6) % 6]);
    }

    // One colour per pitch class, so octaves share a colour and a melody reads as a pattern.
    inline juce::Colour pitchColour(int pitch)
    {
        static const juce::uint32 sprinkles[] = { 0xffff85bd, 0xffff9a8f, 0xffffb877, 0xffffd37a, 0xffffe88a, 0xffc4e88a,
                                                  0xff8fe3b8, 0xff7fdcd8, 0xff8fc8ff, 0xffa9a8ff, 0xffc9a0ff, 0xffe79cf0 };
        return juce::Colour(sprinkles[((pitch % 12) + 12) % 12]);
    }
}
