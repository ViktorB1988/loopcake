#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Song.h"

// Strip with the insert effects of one track: a card per effect (on/off, remove, three parameter
// bars) and an "Add effect" card. Drag a bar to set a value, double-click it to reset.
class EffectsPanel : public juce::Component, private juce::Timer
{
public:
    explicit EffectsPanel(const Song& s) : song(s) {}

    static constexpr int panelH = 112;
    int numEffects() const { return effectCount(); }

    int track = 0;   // the track whose effects are shown
    int lane = -1;   // >= 0: the own effects of that take lane of the track

    std::function<void(int track)> onAdd;
    std::function<void(int track, int slot)> onRemove;
    std::function<void(int track, int slot)> onToggleBypass;
    std::function<void(int track, int slot)> onOpenPlugin;   // show a VST3 effect's own window
    std::function<void(int track, int slot, int param, float value)> onParam;

    // A newly added effect fades in and glows briefly, so the eye goes to it and its settings.
    void flashSlot(int slot)
    {
        flashIndex = slot;
        flashStartMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz(60);
    }

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override { dragSlot = -1; }
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    static constexpr int cardW = 190, addW = 190, cardGap = 18, margin = 8, top = 20, rowH = 19, labelW = 54, valueW = 46;

    enum class Part { none, bypass, remove, param, add, open };
    struct Hit { Part part = Part::none; int slot = -1, param = -1; };

    juce::Rectangle<int> cardRect(int slot) const { return { margin + slot * (cardW + cardGap), top, slot >= effectCount() ? addW : cardW, getHeight() - top - 6 }; }
    juce::Rectangle<int> bypassRect(int slot) const { auto c = cardRect(slot); return { c.getRight() - 72, c.getY() + 4, 40, 16 }; }
    juce::Rectangle<int> removeRect(int slot) const { auto c = cardRect(slot); return { c.getRight() - 28, c.getY() + 4, 20, 16 }; }
    juce::Rectangle<int> openRect(int slot) const { auto c = cardRect(slot); return { c.getX() + 10, c.getY() + 28, c.getWidth() - 20, 26 }; }
    juce::Rectangle<int> barRect(int slot, int param) const
    {
        auto c = cardRect(slot);
        return { c.getX() + 10 + labelW, c.getY() + 29 + param * rowH, c.getWidth() - 20 - labelW - valueW, 8 };   // label | bar | value on one row
    }

    const std::vector<EffectSlot>& list() const
    {
        static const std::vector<EffectSlot> none;
        if (track < 0 || track >= (int) song.tracks.size())
            return none;
        return lane >= 0 ? laneSettingsOf(song.tracks[(size_t) track], lane).effects : song.tracks[(size_t) track].effects;
    }
    int effectCount() const { return (int) list().size(); }
    Hit hitTest(juce::Point<int> p) const;
    void setParamFromX(int slot, int param, int x);

    void timerCallback() override
    {
        if (juce::Time::getMillisecondCounterHiRes() - flashStartMs > flashMs)
        {
            stopTimer();
            flashIndex = -1;
        }
        repaint();
    }
    static constexpr double flashMs = 800.0, fadeInMs = 300.0;
    bool addVisible() const { return flashIndex < 0 || juce::Time::getMillisecondCounterHiRes() - flashStartMs >= fadeInMs; }
    int flashIndex = -1;
    double flashStartMs = 0.0;

    const Song& song;
    int dragSlot = -1, dragParam = -1;
};
