#pragma once

#include <functional>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Palette.h"

// Messages for the user, one slim row each below the transport buttons ("No MIDI input detected" ...). Every row has an x button.
// A notice that was closed stays away until its cause has gone and comes back again (see clear).
class NoticeBar : public juce::Component
{
public:
    enum class Kind { info, warning };

    std::function<void()> onLayoutChanged;   // the number of rows changed: the owner makes room

    // Shows (or updates) the notice `id`, unless the user closed it and the cause has not gone away in between.
    // `actionText` (optional) adds a small button inside the message; clicking it calls `action`.
    void post(const juce::String& id, const juce::String& message, Kind kind = Kind::info,
              const juce::String& actionText = {}, std::function<void()> action = nullptr)
    {
        if (closed.contains(id))
            return;
        for (auto& n : notices)
            if (n.id == id)
            {
                if (n.message != message || n.kind != kind || n.actionText != actionText)
                {
                    n.message = message;
                    n.kind = kind;
                    n.actionText = actionText;
                    n.action = std::move(action);
                    changed();
                }
                return;
            }
        notices.push_back({ id, message, kind, actionText, std::move(action) });
        changed();
    }

    // The cause is gone: the notice disappears and may be shown again if it returns.
    void clear(const juce::String& id)
    {
        closed.removeString(id);
        for (size_t i = 0; i < notices.size(); ++i)
            if (notices[i].id == id)
            {
                notices.erase(notices.begin() + (long) i);
                changed();
                return;
            }
    }

    int heightNeeded() const { return notices.empty() ? 0 : (int) notices.size() * (rowH + gap) + glow; }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::rollBg);   // the dark background of the piano roll tool bar
        g.setColour(Palette::gridBar.withAlpha(0.45f));   // divider above the messages (like the one above the transport row)
        g.fillRect(0, 0, getWidth(), 1);
        g.setFont(font());
        int y = glow;
        for (const auto& n : notices)
        {
            const auto pill = pillRect(n, y).toFloat();
            for (int k = glow; k >= 1; --k)   // soft glow: wider and fainter rings around the pill
            {
                const float a = 0.22f * std::pow(1.0f - (float) k / (float) (glow + 1), 2.0f);
                g.setColour(Palette::toolButton.withAlpha(a));
                g.fillRoundedRectangle(pill.expanded((float) k), 6.0f + (float) k);
            }
            g.setColour(Palette::toolButton);   // exactly like a switched-on tool button ("Show other clips")
            g.fillRoundedRectangle(pill.reduced(0.75f), 6.0f);
            g.setColour(Palette::bg);
            const float actionW = n.actionText.isEmpty() ? 0.0f : actionWidth(n);
            g.drawText(n.message, pill.withTrimmedLeft(12.0f).withTrimmedRight(28.0f + actionW + 6.0f).toNearestInt(), actionW > 0.0f ? juce::Justification::centredRight : juce::Justification::centred, false);
            if (actionW > 0.0f)
            {
                const auto ab = actionRect(pill.toNearestInt(), n).toFloat();
                g.setColour(Palette::bg.withAlpha(0.28f));
                g.fillRoundedRectangle(ab, 4.0f);
                g.setColour(Palette::bg);
                g.drawText(n.actionText, ab.toNearestInt(), juce::Justification::centred);
            }
            const auto x = closeRect(pill.toNearestInt());
            g.setColour(Palette::bg.withAlpha(0.8f));
            g.drawLine((float) x.getX() + 8, (float) x.getY() + 8, (float) x.getRight() - 8, (float) x.getBottom() - 8, 1.6f);
            g.drawLine((float) x.getX() + 8, (float) x.getBottom() - 8, (float) x.getRight() - 8, (float) x.getY() + 8, 1.6f);
            y += rowH + gap;
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        int y = glow;
        for (size_t i = 0; i < notices.size(); ++i, y += rowH + gap)
            if (notices[i].action && actionRect(pillRect(notices[i], y), notices[i]).contains(e.getPosition()))
            {
                auto act = notices[i].action;   // (the callback may change the notices)
                act();
                return;
            }
            else if (closeRect(pillRect(notices[i], y)).expanded(3).contains(e.getPosition()))
            {
                closed.addIfNotAlreadyThere(notices[i].id);
                notices.erase(notices.begin() + (long) i);
                changed();
                return;
            }
    }

private:
    static constexpr int rowH = 24, glow = 8, gap = glow + 2;   // glow: room for the soft light around a message
    struct Notice { juce::String id, message; Kind kind; juce::String actionText; std::function<void()> action; };
    float actionWidth(const Notice& n) const { return n.actionText.isEmpty() ? 0.0f : std::ceil(juce::GlyphArrangement::getStringWidth(font(), n.actionText)) + 18.0f; }
    juce::Rectangle<int> actionRect(juce::Rectangle<int> pill, const Notice& n) const { return pill.withTrimmedRight(28).removeFromRight((int) actionWidth(n)).reduced(0, 3); }

    juce::Font font() const { return juce::Font(juce::FontOptions(Palette::fs(12.5f))); }
    // The message sits centred in a pill that is as wide as its text (at most the window) with the x at its right end.
    juce::Rectangle<int> pillRect(const Notice& n, int y) const
    {
        const int w = juce::jmin(getWidth() - 20, (int) std::ceil(juce::GlyphArrangement::getStringWidth(font(), n.message)) + 12 + 28 + (int) (actionWidth(n) > 0.0f ? actionWidth(n) + 14.0f : 0.0f));
        return { (getWidth() - w) / 2, y, w, rowH };
    }
    static juce::Rectangle<int> closeRect(juce::Rectangle<int> pill) { return pill.removeFromRight(26); }
    void changed()
    {
        repaint();
        if (onLayoutChanged)
            onLayoutChanged();
    }

    std::vector<Notice> notices;
    juce::StringArray closed;   // closed by the user; stay hidden until clear() is called for them
};
