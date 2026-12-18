#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Palette.h"

// The row of open projects above the transport bar: one tab per project with its name and a x to close it, and a + for a new one.
class ProjectTabs : public juce::Component
{
public:
    struct Tab { juce::String name; bool dirty = false; };

    std::function<void(int)> onSelect, onClose;
    std::function<void(int from, int to)> onMove;   // a tab was dragged to a new place
    std::function<void()> onNew;
    std::function<void(int, const juce::String&)> onRename;   // renaming was confirmed (double-click a tab, or its right-click menu)

    void setTabs(std::vector<Tab> t, int activeIndex)
    {
        bool same = activeIndex == active && t.size() == tabs.size();
        for (size_t i = 0; same && i < t.size(); ++i)
            same = t[i].name == tabs[i].name && t[i].dirty == tabs[i].dirty;
        if (same)
            return;
        tabs = std::move(t);
        active = activeIndex;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::rollBg);   // the same dark as the transport row below
        g.setFont(Palette::fs(13.0f));
        for (int i = 0; i < (int) tabs.size(); ++i)
        {
            const auto r = tabRect(i).toFloat();
            const bool on = i == active, hot = i == hoverTab;
            g.setColour(on ? Palette::topBar : hot ? Palette::control.withAlpha(0.7f) : Palette::control.withAlpha(0.35f));
            g.fillRoundedRectangle(r.withTrimmedBottom(-6.0f), 7.0f);   // rounded on top, runs into the bar below
            if (on)
            {
                // outline round the whole tab except the bottom (it runs into the bar below)
                const auto o = r.reduced(0.75f);
                const float rad = 7.0f, bottom = r.getBottom() + 6.0f;
                juce::Path edge;
                edge.startNewSubPath(o.getX(), bottom);
                edge.lineTo(o.getX(), o.getY() + rad);
                edge.quadraticTo(o.getX(), o.getY(), o.getX() + rad, o.getY());
                edge.lineTo(o.getRight() - rad, o.getY());
                edge.quadraticTo(o.getRight(), o.getY(), o.getRight(), o.getY() + rad);
                edge.lineTo(o.getRight(), bottom);
                g.setColour(Palette::accent);
                g.strokePath(edge, juce::PathStrokeType(1.5f));
            }
            const auto cr = closeRect(i).toFloat();
            g.setColour(on ? Palette::text : Palette::dim);
            auto label = tabs[(size_t) i].name;
            g.drawText(label + (tabs[(size_t) i].dirty ? "  *" : ""), r.withTrimmedLeft(12.0f).withTrimmedRight(30.0f), juce::Justification::centredLeft, true);
            if (i == hoverClose)
            {
                g.setColour(Palette::text.withAlpha(0.18f));
                g.fillEllipse(cr);
            }
            g.setColour(i == hoverClose || on ? Palette::text : Palette::dim);
            const auto c = cr.getCentre();
            g.drawLine(c.x - 3.5f, c.y - 3.5f, c.x + 3.5f, c.y + 3.5f, 1.4f);
            g.drawLine(c.x - 3.5f, c.y + 3.5f, c.x + 3.5f, c.y - 3.5f, 1.4f);
        }
        const auto pr = plusRect().toFloat();
        if (hoverPlus)
        {
            g.setColour(Palette::control);
            g.fillRoundedRectangle(pr, 5.0f);
        }
        g.setColour(hoverPlus ? Palette::text : Palette::dim);
        const auto c = pr.getCentre();
        g.drawLine(c.x - 5.0f, c.y, c.x + 5.0f, c.y, 1.5f);
        g.drawLine(c.x, c.y - 5.0f, c.x, c.y + 5.0f, 1.5f);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragIndex < 0)
            return;
        if (!dragging && std::abs(e.x - dragStartX) < 6)
            return;
        dragging = true;
        const int target = juce::jlimit(0, (int) tabs.size() - 1, (e.x - 8) / (tabW() + 4));
        if (target != dragIndex)
        {
            const int from = dragIndex;
            dragIndex = target;
            if (onMove) onMove(from, target);   // the others slide aside
        }
    }

    void mouseUp(const juce::MouseEvent&) override { dragIndex = -1; dragging = false; }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        for (int i = 0; i < (int) tabs.size(); ++i)
            if (tabRect(i).contains(e.getPosition()) && !closeRect(i).expanded(3).contains(e.getPosition()))
                startRename(i);
    }

    void startRename(int i)
    {
        if (i < 0 || i >= (int) tabs.size())
            return;
        editor = std::make_unique<juce::TextEditor>();
        editor->setText(tabs[(size_t) i].name, false);
        editor->setBounds(tabRect(i).reduced(6, 4).withTrimmedRight(18));
        editor->setColour(juce::TextEditor::backgroundColourId, Palette::bg);
        editor->setColour(juce::TextEditor::textColourId, Palette::text);
        editor->setColour(juce::TextEditor::outlineColourId, Palette::accent);
        editor->setColour(juce::TextEditor::focusedOutlineColourId, Palette::accent);
        editor->setSelectAllWhenFocused(true);
        editor->onReturnKey = [this, i] { finishRename(i, true); };
        editor->onEscapeKey = [this, i] { finishRename(i, false); };
        editor->onFocusLost = [this, i] { finishRename(i, true); };
        addAndMakeVisible(*editor);
        editor->grabKeyboardFocus();
    }

    void mouseMove(const juce::MouseEvent& e) override { hover(e.getPosition()); }
    void mouseExit(const juce::MouseEvent&) override { hoverTab = hoverClose = -1; hoverPlus = false; repaint(); }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto p = e.getPosition();
        if (plusRect().contains(p))
        {
            if (onNew) onNew();
            return;
        }
        for (int i = 0; i < (int) tabs.size(); ++i)
            if (tabRect(i).contains(p))
            {
                if (e.mods.isPopupMenu())
                {
                    juce::PopupMenu m;
                    m.addItem(1, "Rename...");
                    m.addItem(2, "Close");
                    m.showMenuAsync(juce::PopupMenu::Options(), [this, i](int r)
                    {
                        if (r == 1) startRename(i);
                        else if (r == 2 && onClose) onClose(i);
                    });
                    return;
                }
                if (e.mods.isMiddleButtonDown() || closeRect(i).expanded(3).contains(p))
                {
                    if (onClose) onClose(i);
                }
                else
                {
                    if (onSelect) onSelect(i);
                    dragIndex = i;   // may turn into a drag that rearranges the tabs
                    dragStartX = p.x;
                    dragging = false;
                }
                return;
            }
    }

private:
    std::unique_ptr<juce::TextEditor> editor;

    void finishRename(int i, bool accept)
    {
        if (editor == nullptr)
            return;
        const auto text = editor->getText();
        // (deleted later: this runs from inside one of the editor's own callbacks)
        juce::MessageManager::callAsync([e = std::shared_ptr<juce::TextEditor>(std::move(editor))] {});
        editor = nullptr;
        if (accept && onRename)
            onRename(i, text);
    }

    std::vector<Tab> tabs;
    int active = 0, hoverTab = -1, hoverClose = -1;
    bool hoverPlus = false;
    int dragIndex = -1, dragStartX = 0;
    bool dragging = false;

    int tabW() const
    {
        const int n = juce::jmax(1, (int) tabs.size());
        return juce::jlimit(110, 230, (getWidth() - 16 - 40) / n - 4);
    }
    juce::Rectangle<int> tabRect(int i) const   { return { 8 + i * (tabW() + 4), 4, tabW(), getHeight() - 4 }; }
    juce::Rectangle<int> closeRect(int i) const { const auto r = tabRect(i); return { r.getRight() - 24, r.getY() + (r.getHeight() - 16) / 2 + 1, 16, 16 }; }
    juce::Rectangle<int> plusRect() const       { return { 8 + (int) tabs.size() * (tabW() + 4) + 2, 6, 24, getHeight() - 8 }; }

    void hover(juce::Point<int> p)
    {
        int t = -1, c = -1;
        for (int i = 0; i < (int) tabs.size(); ++i)
            if (tabRect(i).contains(p))
            {
                t = i;
                if (closeRect(i).expanded(3).contains(p)) c = i;
            }
        const bool plus = plusRect().contains(p);
        if (t != hoverTab || c != hoverClose || plus != hoverPlus)
        {
            hoverTab = t; hoverClose = c; hoverPlus = plus;
            repaint();
        }
    }
};
