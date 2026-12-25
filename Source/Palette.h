#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Loopcake colours: every track is a layer of the cake (own pastel colour), every note is a sprinkle
// (colour follows the pitch).
namespace Palette
{
    // The interface colours are plain variables that setTheme() overwrites, so everything that reads them (or holds a reference to
    // them, as the anonymous-namespace aliases in the .cpp files do) follows a theme change. Components that copy colours into
    // JUCE widgets (setColour) re-apply them in applyColours().
    inline juce::Colour bg, text, dim, control, accent, alert, amber, card, edge, laneArmed, lane, deep;
    inline juce::Colour gridBeat, gridSub, gridBar, playhead, panel, panelEdge, highlight, faint, recording, headerArmed;
    inline juce::Colour buttonOn;                 // lit state of the play button and the piano roll buttons ("strawberry cream" in the default theme)
    inline juce::Colour playButton;               // the play button ("strawberry cream" in the default theme)
    inline juce::Colour armedMark;                // marks the highlighted track (marker bar and outline); orange in the default theme
    inline juce::Colour toolButton;               // the piano roll's tool buttons ("strawberry cream" in the default theme)
    inline juce::Colour accentOn;                 // fill of a switched-on button (text on it is Palette::text)
    inline juce::Colour rollBg, rowWhite, rowBlack, rollSub, rollBar;   // piano roll
    inline juce::Colour muteWash;                 // laid over the clips of a muted track
    inline juce::Colour soundingNote;             // a note that plays right now / the key you hold
    inline juce::Colour topBar;                   // title/menu/transport band at the top of the window
    inline juce::Colour crumb;                    // sponge crumbs on the lanes (alpha 0 = none)
    inline bool lightTheme = false;
    inline bool flatLanes = false;                // lanes use their own colour instead of a darker shade of it

    enum Theme { midnight, vanillaLight, vanillaDark, numThemes };
    inline const char* themeName(int t)
    {
        static const char* names[numThemes] = { "Midnight berry (dark)", "Vanilla sponge (light)", "Vanilla sponge (dark)" };
        return names[t < 0 || t >= numThemes ? 0 : t];
    }
    inline int currentTheme = -1;

    // Size of the whole interface (text and layout). 90 % is the size the layout was designed at; other sizes scale it.
    inline constexpr int uiPercents[] = { 70, 75, 80, 85, 90, 95, 100, 105, 110, 115, 120, 125, 130, 135, 140, 145, 150, 155, 160 };   // in steps of five percent
    inline int uiPercent = 90;
    // Font size: every font size in the app goes through fs(), so one setting scales them all and keeps their relation to each other.
    inline constexpr int fontPercents[] = { 85, 100, 115, 130 };
    inline int fontPercent = 100;
    inline float fs(float size) { return size * (float) fontPercent / 100.0f; }

    inline void applyUiScale(int percent)
    {
        uiPercent = percent;
        juce::Desktop::getInstance().setGlobalScaleFactor((float) percent / 90.0f);
    }

    inline void setTheme(int t)
    {
        if (t < 0 || t >= numThemes) t = midnight;
        currentTheme = t;
        auto c = [](juce::uint32 v) { return juce::Colour(v); };
        lightTheme = (t == vanillaLight);
        flatLanes = (t != midnight);
        switch (t)
        {
            case vanillaLight:   // cream, chocolate text, strawberry accent
                bg = c(0xfffff6ea); text = c(0xff5a3a2e); dim = c(0xff9c7a68); control = c(0xffffd9e6); accent = c(0xffe8588a);
                alert = c(0xffd6453f); amber = c(0xffd9922f); card = c(0xfffff0dd); edge = c(0xffecd2b8); laneArmed = c(0xffffdcc0);
                lane = c(0xffffeed8); deep = c(0xfff1e2cf); gridBeat = c(0xffddc4ac); gridSub = c(0xffe6d3bd); gridBar = c(0xffbc9a80);
                playhead = c(0xff6a3a20); panel = c(0xffffe6c8); panelEdge = c(0xffd9b48c); highlight = c(0xffffc7d9); faint = c(0xffb79a86);
                recording = c(0xffd9453f); headerArmed = c(0xffffd5b8); accentOn = c(0xffffb3cf);
                rollBg = c(0xfff6e6d2); rowWhite = c(0xfffff1de); rowBlack = c(0xffeedcc4); rollSub = c(0xffe9d2b8); rollBar = c(0xffb08a6a);
                muteWash = c(0xffe3d3bf); soundingNote = c(0xff6a3a20); topBar = c(0xffffdbe8); crumb = c(0x2b6e3c1e);
                break;
            case vanillaDark:    // cocoa-brown base, vanilla cream text, caramel accent
                bg = c(0xff2a1d17); text = c(0xfffff1dc); dim = c(0xffc4a58c); control = c(0xff4d392d); accent = c(0xfff4c987);
                alert = c(0xffff6b6b); amber = c(0xffd9a43f); card = c(0xff33241c); edge = c(0xff5e4636); laneArmed = c(0xff4a352a);
                lane = c(0xff35261e); deep = c(0xff251a14); gridBeat = c(0xff665543); gridSub = c(0xff5e4d3c); gridBar = c(0xff9b8469);
                playhead = c(0xffffe9b8); panel = c(0xff3a2a21); panelEdge = c(0xff7a5c46); highlight = c(0xff6a4a2e); faint = c(0xff8a7060);
                recording = c(0xffd9453f); headerArmed = c(0xff3f2e24); accentOn = c(0xff926f4c);
                rollBg = c(0xff1f1510); rowWhite = c(0xff2b1e17); rowBlack = c(0xff1f1510); rollSub = c(0xff35261e); rollBar = c(0xff8a6c52);
                muteWash = c(0xff1c1410); soundingNote = c(0xffffffff); topBar = c(0xff33241c); crumb = c(0x29ffdcaa);
                break;
            default:             // Midnight berry: the original look
                bg = c(0xff2b1f38); text = c(0xfffbeef8); dim = c(0xffb9a3c4); control = c(0xff473659); accent = c(0xffff85bd);
                alert = c(0xffff6b6b); amber = c(0xffd9a43f); card = c(0xff30243f); edge = c(0xff5a4670); laneArmed = c(0xff4a3052);
                lane = c(0xff36294a); deep = c(0xff1f1629); gridBeat = c(0xff7a62a0); gridSub = c(0xff5f4a82); gridBar = c(0xffb89ad8);
                playhead = c(0xfffff0b8); panel = c(0xff3a2c4a); panelEdge = c(0xff6d5688); highlight = c(0xff7a2f55); faint = c(0xff8f7a9e);
                recording = c(0xffd9453f); headerArmed = c(0xff45304f); accentOn = c(0xffff85bd).darker(0.4f);
                rollBg = c(0xff1d1428); rowWhite = c(0xff271b34); rowBlack = c(0xff1d1428); rollSub = c(0xff2f2340); rollBar = c(0xff6e5a82);
                muteWash = c(0xff1c1c20); soundingNote = c(0xffffffff); topBar = bg; crumb = c(0x00000000);
                break;
        }
        buttonOn = (t == midnight) ? c(0xfff2799f) : accent;
        playButton = (t == midnight) ? c(0xfff2799f) : accent;
        armedMark = (t == midnight) ? c(0xfff0b46a) : accent;
        toolButton = (t == midnight) ? c(0xfff2799f) : accent;
    }
    // The default theme is set before main() runs, so anything created at start-up already has colours.
    inline const bool themeInit = (setTheme(midnight), true);

    // Track colours. A track has a colour index (Track::colour); -1 means the default, which is the same for every track.
    constexpr int numSwatches = 16;
    inline juce::Colour swatch(int i)
    {
        // "Berry sunset": a gradient from pink through peach to violet and blue, then greens, yellow and stronger tones
        static const juce::uint32 layers[numSwatches] = { 0xfff2799f, 0xfff594b8, 0xffffb08a, 0xffffcb8a, 0xffd79cf0, 0xffb49bf5, 0xff8f9df2, 0xff8cc4f2,
                                                          0xff8fe0a8, 0xff7fdcd8, 0xffc4e88a, 0xffffe88a, 0xffff8a80, 0xffe57ad8, 0xffd4b59a, 0xffb9c27a };
        return juce::Colour(layers[((i % numSwatches) + numSwatches) % numSwatches]);
    }
    inline const char* swatchName(int i)
    {
        static const char* names[numSwatches] = { "Cherry", "Rose", "Peach", "Apricot", "Orchid", "Wisteria", "Periwinkle", "Ice",
                                                  "Mint", "Lagoon", "Lime", "Lemon", "Coral", "Fuchsia", "Mocha", "Olive" };
        return names[((i % numSwatches) + numSwatches) % numSwatches];
    }
    // The same swatches as strong colours for controller LEDs, where the soft screen tones would look alike.
    inline juce::Colour ledColour(int i)
    {
        static const juce::uint32 leds[numSwatches] = { 0xffff003c, 0xffff3c82, 0xffff5014, 0xffff9600, 0xffbe00ff, 0xff6e1eff, 0xff1428ff, 0xff0096ff,
                                                        0xff00ff5a, 0xff00ffc8, 0xff8cff00, 0xffffe600, 0xffff0000, 0xffff00c8, 0xff964614, 0xff788200 };
        return juce::Colour(leds[i < 0 ? 0 : i % numSwatches]);
    }
    inline juce::Colour trackColour(int colourIndex) { return swatch(colourIndex < 0 ? 0 : colourIndex); }

    // One colour per pitch class, so octaves share a colour and a melody reads as a pattern.
    inline juce::Colour pitchColour(int pitch)
    {
        static const juce::uint32 sprinkles[] = { 0xffff85bd, 0xffff9a8f, 0xffffb877, 0xffffd37a, 0xffffe88a, 0xffc4e88a,
                                                  0xff8fe3b8, 0xff7fdcd8, 0xff8fc8ff, 0xffa9a8ff, 0xffc9a0ff, 0xffe79cf0 };
        const juce::Colour c(sprinkles[((pitch % 12) + 12) % 12]);
        return lightTheme ? c.darker(0.35f) : c;
    }
}
