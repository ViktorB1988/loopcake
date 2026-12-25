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
    bool notesEnabled = true;       // Notes needs a selected clip
    juce::String editing;           // piano roll open: what is being edited (shown as a pink bar), empty = none

    std::function<void(int tab)> onSelect;
    bool mixerOpen = false;         // the mixer button at the right end of the strip is lit while the mixer panel is open
    std::function<void()> onMixer;
    bool followLine = false, followClip = false;   // the two view toggles left of the mixer button
    std::function<void()> onFollowLine, onFollowClip;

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

        {
            const auto m = mixerRect().reduced(2, 2).toFloat();
            g.setColour(mixerOpen ? accent : Palette::control);
            g.fillRoundedRectangle(m, 6.0f);
            g.setColour(mixerOpen ? accent : edge.brighter(0.3f));
            g.drawRoundedRectangle(m, 6.0f, 1.0f);
            g.setColour(mixerOpen ? bg : text);
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(16.0f), juce::Font::bold)));
            g.drawText("Mixer", mixerRect(), juce::Justification::centred);
        }

        for (int i = 0; i < 2; ++i)
        {
            const bool on = i == 0 ? followLine : followClip;
            const auto b = followRect(i).reduced(2, 5).toFloat();
            g.setColour(on ? accent : Palette::control);
            g.fillRoundedRectangle(b, 6.0f);
            g.setColour(on ? accent : edge.brighter(0.3f));
            g.drawRoundedRectangle(b, 6.0f, 1.0f);
            g.setColour(on ? bg : text);
            g.setFont(Palette::fs(13.0f));
            g.drawText(i == 0 ? "Follow line" : "Follow clip", followRect(i), juce::Justification::centred);
        }

        if (active < 0)
        {
            // "Click a clip, then press [Enter] to edit its notes   [G] step sequencer", the keys drawn as little key caps
            const int y = handleH, h = height - handleH;
            int x = tabRect(2).getRight() + 20;
            auto textPart = [&](const juce::String& t)
            {
                g.setColour(text);
                g.setFont(Palette::fs(15.5f));
                const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), t) + 2;
                g.drawText(t, x, y, w, h, juce::Justification::centredLeft);
                x += w;
            };
            auto keyCap = [&](const juce::String& k)
            {
                g.setFont(juce::Font(juce::FontOptions(Palette::fs(14.5f), juce::Font::bold)));
                const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), k) + 18;
                const auto cap = juce::Rectangle<int>(x + 3, y + 6, w, h - 12).toFloat();
                g.setColour(Palette::control);
                g.fillRoundedRectangle(cap, 4.0f);
                g.setColour(accent.withAlpha(0.8f));
                g.drawRoundedRectangle(cap, 4.0f, 1.0f);
                g.setColour(text);
                g.drawText(k, cap.toNearestInt(), juce::Justification::centred);
                x += w + 6;
            };
            textPart("Click a clip, then press ");
            keyCap("Enter");
            textPart("to edit its notes");
            x += 22;
            keyCap("G");
            textPart("step sequencer");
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
        for (int i = 0; i < 2; ++i)
            if (followRect(i).contains(e.getPosition()))
            {
                if (auto& fn = i == 0 ? onFollowLine : onFollowClip)
                    fn();
                return;
            }
        for (int i = 0; i < 3; i += 2)
            if (tabRect(i).contains(e.getPosition()) && (i != 0 || notesEnabled) && onSelect)
                onSelect(i);
    }


private:
    juce::Rectangle<int> tabRect(int i) const { const int slot = i == 2 ? 1 : 0; return { 10 + slot * 112, handleH, 108, height - handleH }; }
    juce::Rectangle<int> followRect(int i) const { return { mixerRect().getX() - 8 - (2 - i) * 104, handleH, 100, height - handleH }; }
    juce::Rectangle<int> mixerRect() const   { return { getWidth() - 10 - 108, handleH, 108, height - handleH }; }   // bottom right
};

// Thin handle on the top edge of the notes / steps panel: drag it up or down to change the panel's height.
class PanelGrip : public juce::Component
{
public:
    static constexpr int height = 7;
    std::function<void()> onDragStart;
    std::function<void(int totalDy)> onDrag;   // pixels moved since the drag started (negative = up)

    PanelGrip() { setMouseCursor(juce::MouseCursor::UpDownResizeCursor); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::bg);   // solid: the tracks must not show through
        g.setColour(Palette::accent.withAlpha(0.55f));
        g.drawHorizontalLine(0, 0.0f, (float) getWidth());
        g.setColour(Palette::dim.withAlpha(0.6f));
        for (int k = -2; k <= 2; ++k)
            g.fillRect(getWidth() / 2 + k * 8, 3, 3, 2);
    }
    void mouseDown(const juce::MouseEvent&) override { if (onDragStart) onDragStart(); }
    void mouseDrag(const juce::MouseEvent& e) override { if (onDrag) onDrag(e.getDistanceFromDragStartY()); }
};
