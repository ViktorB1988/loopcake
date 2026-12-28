#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// Tab strip on top of the bottom panel: Notes | Steps, a close button, and a thin handle on its top edge
// that is dragged to change the panel's height.
class BottomTabs : public juce::Component
{
public:
    static constexpr int height = 42, handleH = 6;

    int active = 0;                 // 0 = Notes, 2 = Steps (1 was the mixer, which is now a panel of its own)
    bool notesEnabled = true;       // Notes needs a track
    juce::String editing;           // piano roll open: what is being edited (shown as a pink bar), empty = none

    std::function<void(int tab)> onSelect;
    bool mixerOpen = false;         // the mixer button at the right end of the strip is lit while the mixer panel is open
    std::function<void()> onMixer;
    bool melodiesOpen = false;      // the Melodies button left of it: lit while that panel is open
    std::function<void()> onMelodies;
    bool beatsOpen = false;         // the "Beats" list (it shares its place with the melodies)
    std::function<void()> onBeats, onBeatBuilder;

    void paint(juce::Graphics& g) override
    {
        const juce::Colour bg = Palette::bg, edge = Palette::edge, text = Palette::text, dim = Palette::dim, accent = Palette::accent;
        g.fillAll(Palette::card);   // its own panel colour, not the window background
        g.setColour(accent.withAlpha(0.7f));
        g.drawHorizontalLine(0, 0.0f, (float) getWidth());

        const char* names[] = { "Notes", "Mixer", "Steps" };
        for (int i = 0; i < 3; ++i)
        {
            if (i == 1)
                continue;
            const auto r = tabRect(i);
            const bool enabled = i != 0 || notesEnabled;
            const auto btn = r.reduced(2, 2).toFloat();
            g.setColour(i == active ? accent : Palette::control.withAlpha(enabled ? 1.0f : 0.5f));
            g.fillRoundedRectangle(btn, 6.0f);
            const bool callToAction = i == 0 && enabled && active != 0;   // a clip is ready to be opened: Notes gets an accent border
            g.setColour(i == active || callToAction ? accent : edge.brighter(0.3f).withAlpha(enabled ? 1.0f : 0.5f));
            g.drawRoundedRectangle(btn, 6.0f, callToAction ? 2.0f : 1.0f);
            g.setColour(i == active ? bg : text.withAlpha(enabled ? 1.0f : 0.45f));
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(16.0f), juce::Font::bold)));
            g.drawText(names[i], r, juce::Justification::centred);
        }

        // At the right end: the panels that open and close.
        for (int k = 0; k < 4; ++k)
        {
            const auto r = k == 0 ? mixerRect() : k == 1 ? melodiesRect() : k == 2 ? beatsRect() : builderRect();
            const bool open = k == 0 ? mixerOpen : k == 1 ? melodiesOpen : k == 2 && beatsOpen;
            const auto m = r.reduced(2, 2).toFloat();
            g.setColour(open ? accent : Palette::control);
            g.fillRoundedRectangle(m, 6.0f);
            g.setColour(open ? accent : edge.brighter(0.3f));
            g.drawRoundedRectangle(m, 6.0f, 1.0f);
            g.setColour(open ? bg : text);
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(16.0f), juce::Font::bold)));
            g.drawText(k == 0 ? "Mixer" : k == 1 ? "Melodies" : k == 2 ? "Beats" : "Beat builder", r, juce::Justification::centred);
        }

        g.setColour(dim);
        g.setFont(Palette::fs(15.0f));
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (mixerRect().contains(e.getPosition()))
        {
            if (onMixer) onMixer();
            return;
        }
        if (melodiesRect().contains(e.getPosition()))
        {
            if (onMelodies) onMelodies();
            return;
        }
        if (beatsRect().contains(e.getPosition()))
        {
            if (onBeats) onBeats();
            return;
        }
        if (builderRect().contains(e.getPosition()))
        {
            if (onBeatBuilder) onBeatBuilder();
            return;
        }
        for (int i = 0; i < 3; i += 2)
            if (tabRect(i).contains(e.getPosition()) && (i != 0 || notesEnabled) && onSelect)
                onSelect(i);
    }


private:
    juce::Rectangle<int> tabRect(int i) const { const int slot = i == 2 ? 1 : 0; return { 10 + slot * 112, handleH, 108, height - handleH }; }
    juce::Rectangle<int> mixerRect() const   { return { getWidth() - 10 - 108, handleH, 108, height - handleH }; }   // bottom right
    juce::Rectangle<int> melodiesRect() const { return mixerRect().translated(-112, 0); }
    juce::Rectangle<int> beatsRect() const    { return mixerRect().translated(-224, 0); }
    juce::Rectangle<int> builderRect() const  { return mixerRect().translated(-344, 0); }   // (a little apart: it opens a popup)
};

// Thin handle on the top edge of the notes / steps panel: drag it up or down to change the panel's height.
class PanelGrip : public juce::Component
{
public:
    static constexpr int height = 7;
    std::function<void()> onDragStart;
    std::function<void(int totalDy)> onDrag;   // pixels moved since the drag started (negative = up; upright: left)

    bool dotsOnly = false;   // lies over the line between two panels: nothing but its dots is drawn

    bool upright = false;    // on the left edge of a panel: the dots stand above each other, and it is dragged sideways

    PanelGrip() { setMouseCursor(juce::MouseCursor::UpDownResizeCursor); }
    void setUpright()
    {
        upright = dotsOnly = true;
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    }

    void paint(juce::Graphics& g) override
    {
        if (! dotsOnly)
        {
            g.fillAll(Palette::bg);   // solid: the tracks must not show through
            g.setColour(Palette::accent.withAlpha(0.55f));
            g.drawHorizontalLine(0, 0.0f, (float) getWidth());
        }
        g.setColour(Palette::dim.withAlpha(0.6f));
        for (int k = -2; k <= 2; ++k)
            if (upright)
                g.fillRect(getWidth() / 2 - 1, getHeight() / 2 + k * 8, 2, 3);
            else
                g.fillRect(getWidth() / 2 + k * 8, 3, 3, 2);
    }
    void mouseDown(const juce::MouseEvent&) override { if (onDragStart) onDragStart(); }
    void mouseDrag(const juce::MouseEvent& e) override { if (onDrag) onDrag(upright ? e.getDistanceFromDragStartX() : e.getDistanceFromDragStartY()); }
};
