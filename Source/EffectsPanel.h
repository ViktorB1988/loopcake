#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Song.h"

// Strip with the insert effects of one track: a card per effect (on/off, remove, three parameter
// bars) and an "Add effect" card. Drag a bar to set a value, double-click it to reset.
class EffectsPanel : public juce::Component
{
public:
    explicit EffectsPanel(const Song& s) : song(s) {}

    static constexpr int panelH = 160;

    int track = 0;   // the track whose effects are shown

    std::function<void(int track)> onAdd;
    std::function<void(int track, int slot)> onRemove;
    std::function<void(int track, int slot)> onToggleBypass;
    std::function<void(int track, int slot)> onOpenPlugin;   // show a VST3 effect's own window
    std::function<void(int track, int slot, int param, float value)> onParam;

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override { dragSlot = -1; }
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    static constexpr int cardW = 226, cardGap = 8, margin = 10, top = 28;

    enum class Part { none, bypass, remove, param, add, open };
    struct Hit { Part part = Part::none; int slot = -1, param = -1; };

    juce::Rectangle<int> cardRect(int slot) const { return { margin + slot * (cardW + cardGap), top, cardW, getHeight() - top - 10 }; }
    juce::Rectangle<int> bypassRect(int slot) const { auto c = cardRect(slot); return { c.getRight() - 78, c.getY() + 6, 44, 18 }; }
    juce::Rectangle<int> removeRect(int slot) const { auto c = cardRect(slot); return { c.getRight() - 28, c.getY() + 6, 20, 18 }; }
    juce::Rectangle<int> openRect(int slot) const { auto c = cardRect(slot); return { c.getX() + 10, c.getY() + 52, c.getWidth() - 20, 30 }; }
    juce::Rectangle<int> barRect(int slot, int param) const
    {
        auto c = cardRect(slot);
        return { c.getX() + 10, c.getY() + 52 + param * 34, c.getWidth() - 20, 8 };
    }

    Hit hitTest(juce::Point<int> p) const;
    void setParamFromX(int slot, int param, int x);

    const Song& song;
    int dragSlot = -1, dragParam = -1;
};
