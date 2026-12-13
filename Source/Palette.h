#pragma once

#include <juce_graphics/juce_graphics.h>

// Loopcake colours: every track is a layer of the cake (own pastel colour), every note is a sprinkle
// (colour follows the pitch).
namespace Palette
{
    // Shared interface colours (dark purple theme). Components alias these instead of repeating the numbers.
    inline const juce::Colour bg { 0xff2b1f38 };
    inline const juce::Colour text { 0xfffbeef8 };
    inline const juce::Colour dim { 0xffb9a3c4 };
    inline const juce::Colour control { 0xff473659 };
    inline const juce::Colour accent { 0xffff85bd };
    inline const juce::Colour alert { 0xffff6b6b };
    inline const juce::Colour amber { 0xffd9a43f };
    inline const juce::Colour card { 0xff30243f };
    inline const juce::Colour edge { 0xff5a4670 };
    inline const juce::Colour laneArmed { 0xff40305a };
    inline const juce::Colour lane { 0xff36294a };
    inline const juce::Colour deep { 0xff1f1629 };
    inline const juce::Colour gridBeat { 0xff7a62a0 };
    inline const juce::Colour gridSub { 0xff5f4a82 };
    inline const juce::Colour gridBar { 0xffb89ad8 };
    inline const juce::Colour playhead { 0xfffff0b8 };
    inline const juce::Colour panel { 0xff3a2c4a };
    inline const juce::Colour panelEdge { 0xff6d5688 };
    inline const juce::Colour highlight { 0xff7a2f55 };
    inline const juce::Colour faint { 0xff8f7a9e };
    inline const juce::Colour recording { 0xffd9453f };
    inline const juce::Colour headerArmed { 0xff3b2c52 };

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
