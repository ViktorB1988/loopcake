#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Palette.h"

// Colours and sizes shared by the MainComponent source files.
namespace
{
    const juce::Colour& bg      = Palette::bg;
    const juce::Colour& text    = Palette::text;
    const juce::Colour& dim     = Palette::dim;
    const juce::Colour& track   = Palette::control;
    const juce::Colour& accent  = Palette::accent;
    const juce::Colour& recRed  = Palette::recording;

    constexpr int topBarH = 52, statusH = 22, menuH = 26, tabsH = 30;
    constexpr double countInBeats = 3.0;
}
