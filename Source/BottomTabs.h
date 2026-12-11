#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// Tab strip on top of the bottom panel: Notes | Effects, a close button, and a thin handle on its top edge
// that is dragged to change the panel's height.
class BottomTabs : public juce::Component
{
public:
    static constexpr int height = 32, handleH = 6;

    int active = 0;                 // 0 = Notes, 1 = Mixer
    bool notesEnabled = true;       // Notes needs a selected clip

    std::function<void(int tab)> onSelect;
    std::function<void()> onClose;
    std::function<void()> onDragStart;
    std::function<void(int totalDy)> onDrag;   // pixels the handle has moved since the drag started (negative = up)

    void paint(juce::Graphics& g) override
    {
        const juce::Colour bg(0xff15171a), edge(0xff2f343c), text(0xffe6e8eb), dim(0xff8b93a0), accent(0xff5ab0ff);
        g.fillAll(bg);
        g.setColour(edge);
        g.drawHorizontalLine(0, 0.0f, (float) getWidth());

        // grip dots in the middle of the handle
        g.setColour(dim.withAlpha(0.5f));
        for (int k = -2; k <= 2; ++k)
            g.fillRect(getWidth() / 2 + k * 8, 2, 3, 2);

        const char* names[] = { "Notes", "Mixer" };
        for (int i = 0; i < 2; ++i)
        {
            const auto r = tabRect(i);
            const bool enabled = i != 0 || notesEnabled;
            g.setColour((i == active ? text : dim).withAlpha(enabled ? 1.0f : 0.45f));
            g.setFont(14.0f);
            g.drawText(names[i], r, juce::Justification::centred);
            if (i == active)
            {
                g.setColour(accent);
                g.fillRect(r.getX() + 12, r.getBottom() - 2, r.getWidth() - 24, 2);
            }
        }

        g.setColour(dim);
        g.setFont(15.0f);
        g.drawText(juce::String::charToString(0x00d7), closeRect(), juce::Justification::centred);   // ×
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        setMouseCursor(e.y < handleH ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        resizing = e.y < handleH;
        if (resizing)
        {
            if (onDragStart) onDragStart();
            return;
        }
        if (closeRect().contains(e.getPosition()))
        {
            if (onClose) onClose();
            return;
        }
        for (int i = 0; i < 2; ++i)
            if (tabRect(i).contains(e.getPosition()) && (i != 0 || notesEnabled) && onSelect)
                onSelect(i);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (resizing && onDrag)
            onDrag(e.getDistanceFromDragStartY());
    }

    void mouseUp(const juce::MouseEvent&) override { resizing = false; }

private:
    juce::Rectangle<int> tabRect(int i) const { return { 10 + i * 92, handleH, 88, height - handleH }; }
    juce::Rectangle<int> closeRect() const    { return { getWidth() - 34, handleH, 28, height - handleH }; }
    bool resizing = false;
};
