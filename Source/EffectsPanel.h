#pragma once
#include <map>

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Song.h"
#include "EffectInfo.h"
#include "Palette.h"

// The insert effects of one track as a chain: a card per effect (on/off, remove, three parameter
// bars) and an "Add effect" card, wrapping into further rows. Drag a bar to set a value,
// double-click it to reset, drag a card onto another to change the order.
class EffectsPanel : public juce::Component, private juce::Timer
{
public:
    explicit EffectsPanel(const Song& s) : song(s) {}

    static constexpr int panelH = 112;
    int numEffects() const { return effectCount(); }
    juce::Rectangle<int> addCardRect() const   // where effects are added: a card, or (inside another view) a row of buttons
    {
        if (framed)
            return cardRect(effectCount());
        const int y = stripTop(getWidth());
        const auto buttons = stripButtons(getWidth(), y);
        return { margin, y, getWidth() - 2 * margin, buttons.back().getBottom() - y };
    }

    // Inside another view: how high the cards and the row of buttons are in this width.
    int heightFor(int width) const
    {
        const int y = stripTop(width);
        return effectCount() < maxEffects ? stripButtons(width, y).back().getBottom() + 6 : y;
    }

    // The size that shows `cards` cards in no more than `maxWidth`.
    static juce::Point<int> sizeFor(int cards, int maxWidth)
    {
        const int cols = juce::jlimit(1, juce::jmax(1, cards), (maxWidth - 2 * margin + cardGap) / (cardW + cardGap));
        const int rows = (juce::jmax(1, cards) + cols - 1) / cols;
        return { juce::jmin(maxWidth, 2 * margin + cols * (cardW + cardGap) - cardGap), top + rows * (cardH + 6) };
    }

    int track = 0;   // the track whose effects are shown
    int lane = -1;   // >= 0: the own effects of that take lane of the track
    bool framed = true;   // false: inside another view, without a background of its own

    std::function<void(int track, EffectType type)> onAdd;   // a button of the "Add effect" card
    std::function<void(int track)> onAddPlugin;              // its "Plugin..." button
    std::function<bool()> hasPlugins;                        // are there effect plugins to offer?
    std::function<void(int track, int slot)> onRemove;
    std::function<void(int track, int slot)> onToggleBypass;
    std::function<void(int track, int slot)> onOpenPlugin;   // show a VST3 effect's own window
    std::function<void(int track, int slot, int param, float value)> onParam;
    std::function<void(int track, int from, int to)> onMove;   // a card was dragged to another place

    // A newly added effect fades in and glows briefly, so the eye goes to it and its settings.
    void flashSlot(int slot)
    {
        flashIndex = slot;
        flashStartMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz(60);
    }

    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    static constexpr int cardW = 190, cardGap = 18, margin = 8, top = 20, rowH = 19, labelW = 54, valueW = 46, cardH = panelH - top - 6;

    enum class Part { none, bypass, remove, param, add, open, card };
    struct Hit { Part part = Part::none; int slot = -1, param = -1; };

    // The buttons of the "Add effect" card: the built-in effects, and one for the plugins (a lane has built-in ones only).
    static constexpr int builtIns = 5;
    int addButtons() const { return builtIns + (lane < 0 && hasPlugins && hasPlugins() ? 1 : 0); }
    static juce::String addLabel(int i) { return i < builtIns ? juce::String(effectInfo((EffectType) (i + 1)).name) : juce::String("Plugin..."); }
    int stripTop(int width) const   // under the cards
    {
        const int cols = juce::jmax(1, (width - 2 * margin + cardGap) / (cardW + cardGap));
        return top + (effectCount() + cols - 1) / cols * (cardH + 6);
    }
    // Measuring text is slow and the layout is asked for 30 times a second: each label is measured once.
    static int buttonWidth(const juce::String& label)   // (message thread)
    {
        static std::map<std::pair<juce::String, float>, int> widths;
        const float height = Palette::fs(12.0f);
        auto& w = widths[{ label, height }];
        if (w == 0)
            w = juce::roundToInt(juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(height)), label)) + 16;
        return w;
    }
    std::vector<juce::Rectangle<int>> stripButtons(int width, int y) const   // side by side, in further rows if need be
    {
        std::vector<juce::Rectangle<int>> all;
        int x = margin;
        for (int i = 0; i < addButtons(); ++i)
        {
            const int w = buttonWidth("+ " + addLabel(i));
            if (x > margin && x + w > width - margin)
            {
                x = margin;
                y += 26;
            }
            all.push_back({ x, y, w, 22 });
            x += w + 4;
        }
        return all;
    }
    juce::Rectangle<int> addButtonRect(int i) const   // on the card: three in the first row, two in the second, the plugins below
    {
        if (! framed)
            return stripButtons(getWidth(), stripTop(getWidth()))[(size_t) i];
        const auto c = cardRect(effectCount()).reduced(6, 0);
        const int row = i < 3 ? 0 : i < builtIns ? 1 : 2, inRow = row == 0 ? 3 : row == 1 ? 2 : 1;
        const int col = i < 3 ? i : i < builtIns ? i - 3 : 0, gap = 4;
        const int w = (c.getWidth() - (inRow - 1) * gap) / inRow;
        return { c.getX() + col * (w + gap), c.getY() + 22 + row * 21, w, 18 };
    }

    // As many cards side by side as fit, the rest in further rows.
    juce::Rectangle<int> cardRect(int slot) const
    {
        const int room = getWidth() - 2 * margin;
        const int cols = juce::jmax(1, (room + cardGap) / (cardW + cardGap));
        const int w = juce::jmin((int) cardW, room);
        return { margin + (slot % cols) * (w + cardGap), top + (slot / cols) * (cardH + 6), w, cardH };
    }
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
        const auto& tr = song.tracks[(size_t) track];
        if (lane < 0)
            return tr.effects;
        const auto& own = laneSettingsOf(tr, lane);
        if (own.ownFx)
            return own.effects;
        inherited.clear();   // the track's built-in effects: what the lane gets a copy of when one of them is changed
        for (const auto& e : tr.effects)
            if (e.type != EffectType::vst)
                inherited.push_back(e);
        return inherited;
    }
    mutable std::vector<EffectSlot> inherited;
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
    int moveFrom = -1, moveTo = -1;   // a card being dragged, and where it would go
};
