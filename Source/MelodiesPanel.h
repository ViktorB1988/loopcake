#pragma once

#include <algorithm>
#include <functional>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "DockButton.h"
#include "Melodies.h"
#include "Palette.h"

// The "Melodies for inspiration" panel, docked right or at the bottom: a card per kept clip with a picture of its notes.
// A card can be dragged onto any track (or added to the active one from its right-click menu).
class MelodiesPanel : public juce::Component
{
public:
    std::function<void()> onClose, onDock, onFloat;   // onDock: to the other side; onFloat: a window of its own (in one: dock bottom)
    bool floating = false;                            // in that window
    std::function<void()> onRecord;          // open the recorder
    std::function<void(int)> onAdd, onRename, onDelete, onPreview, onEdit;
    std::function<void(int, juce::Point<int>)> onDrag, onDrop;   // (screen position)
    std::function<void(int, double)> onMark;                     // the start marker was set (beats into the clip)
    std::function<void(int)> onPlayMarked;                       // ... and let go: listen from there
    std::function<void(int from, int to)> onReorder;             // a card was dragged to another place in the list
    std::function<void(int, juce::String)> onCategory;           // it goes into this category (empty: none)
    std::function<void(int)> onNewCategory;                      // ask for the name of a new one for it

    bool beats = false;   // which of the two lists is shown: "Beats for inspiration" or the melodies
    void showKind(bool showBeats)
    {
        beats = showBeats;
        scrollY = 0;
        hover = pressed = -1;
        recordButton.setButtonText(beats ? "Build" : "Record");
        recordButton.setTooltip(beats ? "Open the Beat builder" : "Record a melody");
        repaint();
    }

    explicit MelodiesPanel(const std::vector<Melody>& l) : list(l)
    {
        dockButton.onClick = [this] { if (onDock) onDock(); };
        floatButton.onClick = [this] { if (onFloat) onFloat(); };
        floatButton.setMouseClickGrabsKeyboardFocus(false);
        addAndMakeVisible(floatButton);
        closeButton.setButtonText(juce::String::charToString(0x00d7));
        closeButton.setTooltip("Close");
        closeButton.onClick = [this] { if (onClose) onClose(); };
        recordButton.setTooltip("Record a melody");
        recordButton.onClick = [this] { if (onRecord) onRecord(); };
        for (auto* b : std::initializer_list<juce::TextButton*> { &recordButton, &dockButton, &closeButton })
        {
            b->setWantsKeyboardFocus(false);
            b->setMouseClickGrabsKeyboardFocus(false);
            addAndMakeVisible(b);
        }
        setMouseClickGrabsKeyboardFocus(false);
    }

    void refresh(bool dockedRight, double beatsPerBar)
    {
        right = dockedRight || floating;
        barBeats = beatsPerBar;
        dockButton.set(right && ! floating ? DockButton::Icon::bottom : DockButton::Icon::right);
        floatButton.set(floating ? DockButton::Icon::bottom : DockButton::Icon::undock);
        floatButton.setColour(juce::TextButton::buttonColourId, Palette::control);
        for (auto* b : std::initializer_list<juce::TextButton*> { &recordButton, &dockButton, &closeButton })
        {
            b->setColour(juce::TextButton::buttonColourId, Palette::control);
            b->setColour(juce::TextButton::textColourOffId, Palette::text);
        }
        limitScroll();
        repaint();
    }

    // The card that is being listened to (-1: none): its button shows "stop".
    void setPlaying(int i)
    {
        if (i != playing)
        {
            playing = i;
            position = -1.0;
            repaint();
        }
    }
    int getPlaying() const { return playing; }
    void setPosition(double at)      // of the card that is being listened to
    {
        position = at;
        if (playing >= 0)
            repaint(card(playing));
    }

    void resized() override
    {
        closeButton.setBounds(getWidth() - 36, 8, 28, 22);
        dockButton.setBounds(getWidth() - 68, 8, 28, 22);
        floatButton.setBounds(getWidth() - 100, 8, 28, 22);
        recordButton.setBounds(getWidth() - 172, 8, 68, 22);
        limitScroll();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::rowWhite);
        g.setColour(Palette::panelEdge);
        g.drawRect(getLocalBounds(), 1);
        g.setColour(Palette::text);
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(13.0f), juce::Font::bold)));
        g.drawText(beats ? "Beats for inspiration" : "Melodies for inspiration", 10, 10, juce::jmax(0, getWidth() - 188), 18, juce::Justification::left);

        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(1, header, getWidth() - 2, getHeight() - header - 1);
        if (std::none_of(list.begin(), list.end(), [this](const Melody& m) { return m.beat == beats; }))
        {
            g.setColour(Palette::dim);
            g.setFont(Palette::fs(12.0f));
            g.drawFittedText(beats ? "Nothing here yet. Save a beat from the Beat builder, or right-click a drum clip."
                                   : "Nothing here yet. Right-click a clip and choose \"Add to Melodies for inspiration\".",
                             10, header, juce::jmax(0, getWidth() - 20), 60, juce::Justification::topLeft, 4);
            return;
        }
        const auto places = layout();
        for (const auto& h : places.headings)
        {
            const auto r = h.area.translated(0, -scrollY);
            g.setColour(h.category == moveCategory && overHeading ? Palette::accent : Palette::dim);
            g.setFont(Palette::fs(11.0f));
            g.drawText(h.category.isEmpty() ? juce::String("No category") : h.category, r.getX() + 2, r.getY(), r.getWidth() - 4, r.getHeight() - 2, juce::Justification::bottomLeft);
            g.setColour(Palette::panelEdge.withAlpha(0.55f));
            g.fillRect(r.getX(), r.getBottom() - 1, r.getWidth(), 1);
        }
        for (int i = 0; i < (int) list.size(); ++i)
        {
            const auto r = places.cards[(size_t) i].translated(0, -scrollY);
            if (r.isEmpty() || r.getBottom() < header || r.getY() > getHeight())
                continue;
            const auto& m = list[(size_t) i];
            g.setColour(Palette::control.withAlpha(i == hover ? 0.7f : 0.4f));
            g.fillRoundedRectangle(r.toFloat(), 6.0f);
            g.setColour(Palette::text);
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(12.5f), juce::Font::bold)));
            g.drawText(m.name, r.getX() + 8, r.getY() + 5, r.getWidth() - 44, 16, juce::Justification::left);
            const double bars = m.clip().length / juce::jmax(1.0, barBeats);
            const auto size = juce::String(bars, std::abs(bars - std::round(bars)) < 0.01 ? 0 : 1) + (bars == 1.0 ? " bar" : " bars");
            g.setColour(Palette::dim);
            g.setFont(Palette::fs(11.0f));
            g.drawText(juce::String(instrumentLabel(m.sound.instrument)) + ", " + size, r.getX() + 8, r.getY() + 22, r.getWidth() - 16, 14, juce::Justification::left);
            const auto play = playRect(i);
            g.setColour(i == playing ? Palette::accentOn : Palette::control);
            g.fillRoundedRectangle(play.toFloat(), 4.0f);
            g.setColour(Palette::text);
            const auto icon = play.toFloat().withSizeKeepingCentre(8.0f, 9.0f);
            if (i == playing)
                g.fillRect(icon.withSizeKeepingCentre(8.0f, 8.0f));
            else
            {
                juce::Path triangle;
                triangle.addTriangle(icon.getX(), icon.getY(), icon.getRight(), icon.getCentreY(), icon.getX(), icon.getBottom());
                g.fillPath(triangle);
            }
            if (i == moveTo)   // the dragged card would go here
            {
                g.setColour(Palette::accent);
                g.drawRoundedRectangle(r.toFloat().reduced(1.0f), 6.0f, 2.0f);
            }
            const auto notes = notesRect(i).toFloat();
            paintNotes(g, m.clip(), notes);
            const auto xAt = [&](double beats) { return notes.getX() + (float) juce::jlimit(0.0, 1.0, beats / juce::jmax(0.001, m.clip().length)) * notes.getWidth(); };
            // the start marker: a thin line with a small flag
            const float mx = xAt(m.from);
            juce::Path flag;
            flag.addTriangle(mx - 4.0f, notes.getY() - 4.0f, mx + 4.0f, notes.getY() - 4.0f, mx, notes.getY() + 2.0f);
            g.setColour(Palette::text);
            g.fillPath(flag);
            g.fillRect(mx - 0.5f, notes.getY(), 1.0f, notes.getHeight());
            if (i == playing && position >= 0.0 && position <= m.clip().length)
            {
                g.setColour(Palette::playhead);
                g.fillRect(xAt(position) - 1.0f, notes.getY() - 2.0f, 2.0f, notes.getHeight() + 4.0f);
            }
        }
        const int room = getHeight() - header, content = contentHeight();
        if (content > room && room > 0)
        {
            const float thumbH = juce::jmax(24.0f, (float) room * (float) room / (float) content);
            g.setColour(Palette::dim.withAlpha(0.45f));
            g.fillRoundedRectangle((float) getWidth() - 6.0f, (float) header + ((float) room - thumbH) * (float) scrollY / (float) (content - room), 3.0f, thumbH, 1.5f);
        }
    }

    void mouseMove(const juce::MouseEvent& e) override { setHover(cardAt(e.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { setHover(-1); }

    void mouseDown(const juce::MouseEvent& e) override
    {
        dragging = marking = false;
        pressed = cardAt(e.getPosition());
        if (pressed < 0)
            return;
        if (e.mods.isPopupMenu())
        {
            const int i = pressed;
            pressed = -1;
            juce::PopupMenu m;
            m.addItem(4, i == playing ? "Stop" : "Listen");
            m.addItem(1, "Add to the active track");
            m.addItem(6, "Edit...");
            m.addItem(2, "Rename...");
            const auto names = categories();
            juce::PopupMenu sub;
            sub.addItem(100, "No category", true, list[(size_t) i].category.isEmpty());
            for (int k = 0; k < names.size(); ++k)
                sub.addItem(101 + k, names[k], true, list[(size_t) i].category == names[k]);
            sub.addSeparator();
            sub.addItem(5, "New category...");
            m.addSubMenu("Category", sub);
            m.addSeparator();
            m.addItem(3, "Delete...");
            m.showMenuAsync(juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<MelodiesPanel>(this), melody = list[(size_t) i].id, names](int id)
            {
                if (safe == nullptr)
                    return;
                int i = -1;   // where that melody is by now
                for (int k = 0; k < (int) safe->list.size(); ++k)
                    if (safe->list[(size_t) k].id == melody)
                        i = k;
                if (i < 0)
                    return;
                if (id == 4 && safe->onPreview) safe->onPreview(i);
                if (id == 1 && safe->onAdd)    safe->onAdd(i);
                if (id == 6 && safe->onEdit) safe->onEdit(i);
                if (id == 2 && safe->onRename) safe->onRename(i);
                if (id == 5 && safe->onNewCategory) safe->onNewCategory(i);
                if (id >= 100 && safe->onCategory) safe->onCategory(i, id == 100 ? juce::String() : names[id - 101]);
                if (id == 3 && safe->onDelete) safe->onDelete(i);
            });
        }
        else if (notesRect(pressed).expanded(6, 5).contains(e.getPosition()))
        {
            marking = true;
            mark(e.x);
        }
        else if (playRect(pressed).contains(e.getPosition()))
        {
            const int i = pressed;
            pressed = -1;
            if (onPreview)
                onPreview(i);
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (marking)
            return mark(e.x);
        if (pressed < 0 || (! dragging && e.getDistanceFromDragStart() < 6))
            return;
        dragging = true;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        if (onDrag)
            onDrag(pressed, e.getScreenPosition());
        const int to = placeAt(e.getPosition(), pressed);
        juce::String heading;
        const bool over = headingAt(e.getPosition(), heading);
        if (to != moveTo || over != overHeading || heading != moveCategory)
        {
            moveTo = to;
            overHeading = over;
            moveCategory = heading;
            repaint();
        }
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        const int i = cardAt(e.getPosition());
        if (i >= 0 && ! e.mods.isPopupMenu() && nameRect(i).contains(e.getPosition()) && onRename)
            onRename(i);
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (dragging && pressed >= 0)
        {
            // over the list: it changes places there; elsewhere it goes onto a track
            const int to = placeAt(e.getPosition(), pressed);
            if (getLocalBounds().contains(e.getPosition()))
            {
                if (onDrag)
                    onDrag(pressed, e.getScreenPosition());   // (no outline is left on the tracks)
                juce::String heading;
                if (headingAt(e.getPosition(), heading))
                {
                    if (onCategory && heading != list[(size_t) pressed].category)
                        onCategory(pressed, heading);
                }
                else if (to >= 0 && onReorder)
                    onReorder(pressed, to);
            }
            else if (onDrop)
                onDrop(pressed, e.getScreenPosition());
        }
        if (moveTo >= 0 || overHeading)
        {
            moveTo = -1;
            overHeading = false;
            repaint();
        }
        if (marking && pressed >= 0 && onPlayMarked)
            onPlayMarked(pressed);
        dragging = marking = false;
        pressed = -1;
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        scrollY -= (int) (w.deltaY * 220.0f);
        limitScroll();
        repaint();
    }

private:
    static constexpr int headingH = 18, header = 38, cardH = 84, gap = 6, minCardW = 210;

    int columns() const { return juce::jmax(1, (getWidth() - gap) / (minCardW + gap)); }
    // The user's categories, A to Z. The cards are grouped under them, those without one first (as they arrive);
    // within a group they keep the order of the list. No categories: no headings.
    juce::StringArray categories() const
    {
        juce::StringArray all;
        for (const auto& m : list)
            if (m.beat == beats && m.category.isNotEmpty())
                all.addIfNotAlreadyThere(m.category);
        all.sortNatural();
        return all;
    }
    struct Heading { juce::String category; juce::Rectangle<int> area; };
    struct Layout
    {
        std::vector<juce::Rectangle<int>> cards;   // by the list's numbers, not scrolled
        std::vector<Heading> headings;
        int bottom = 0, last = -1;                 // the end of the content; the card drawn last
    };
    Layout layout() const
    {
        const int cols = columns(), w = (getWidth() - gap) / cols - gap;
        Layout out;
        out.cards.resize(list.size());
        auto groups = categories();
        const bool headed = ! groups.isEmpty();
        groups.insert(0, {});
        int y = header;
        for (const auto& group : groups)
        {
            std::vector<int> in;
            for (int i = 0; i < (int) list.size(); ++i)
                if (list[(size_t) i].beat == beats && list[(size_t) i].category == group)
                    in.push_back(i);
            if (in.empty())
                continue;
            if (headed)
            {
                out.headings.push_back({ group, { gap, y, getWidth() - 2 * gap, headingH } });
                y += headingH + gap;
            }
            for (int k = 0; k < (int) in.size(); ++k)
                out.cards[(size_t) in[(size_t) k]] = { gap + (k % cols) * (w + gap), y + (k / cols) * (cardH + gap), w, cardH };
            y += (((int) in.size() + cols - 1) / cols) * (cardH + gap);
            out.last = in.back();
        }
        out.bottom = y;
        return out;
    }
    juce::Rectangle<int> card(int i) const { return layout().cards[(size_t) i].translated(0, -scrollY); }
    bool headingAt(juce::Point<int> p, juce::String& category) const
    {
        category = {};
        if (getLocalBounds().contains(p) && p.y >= header)
            for (const auto& h : layout().headings)
                if (h.area.translated(0, -scrollY).contains(p))
                {
                    category = h.category;
                    return true;
                }
        return false;
    }
    juce::Rectangle<int> notesRect(int i) const { return card(i).withTrimmedTop(40).reduced(8, 6); }
    void mark(int x)   // the start marker of the pressed card goes to the mouse, in quarter beats
    {
        if (pressed < 0 || pressed >= (int) list.size() || onMark == nullptr)
            return;
        const auto r = notesRect(pressed);
        const double length = list[(size_t) pressed].clip().length;
        const double at = (double) (x - r.getX()) / juce::jmax(1, r.getWidth()) * length;
        onMark(pressed, juce::jlimit(0.0, juce::jmax(0.0, length - 0.25), std::round(at * 4.0) / 4.0));
        repaint();
    }
    juce::Rectangle<int> nameRect(int i) const { const auto r = card(i); return { r.getX(), r.getY(), r.getWidth() - 36, 36 }; }
    // Where a card dragged to `p` would move to: the card under the mouse, the last place below them all, else -1.
    int placeAt(juce::Point<int> p, int from) const
    {
        if (! getLocalBounds().contains(p) || p.y < header || list.empty())
            return -1;
        int to = cardAt(p);
        if (const auto places = layout(); to < 0 && p.y > places.bottom - scrollY)
            to = places.last;
        return to == from ? -1 : to;
    }
    juce::Rectangle<int> playRect(int i) const { const auto r = card(i); return { r.getRight() - 30, r.getY() + 5, 24, 18 }; }
    int contentHeight() const { return layout().bottom - header; }
    int cardAt(juce::Point<int> p) const
    {
        if (p.y >= header)
            for (int i = 0; i < (int) list.size(); ++i)
                if (card(i).contains(p))
                    return i;
        return -1;
    }
    void limitScroll() { scrollY = juce::jlimit(0, juce::jmax(0, contentHeight() - (getHeight() - header)), scrollY); }
    void setHover(int i)
    {
        if (i != hover)
        {
            hover = i;
            repaint();
        }
    }
    // The notes as small bars (a looped clip repeats its pattern).
    static void paintNotes(juce::Graphics& g, const Clip& c, juce::Rectangle<float> r)
    {
        if (c.notes.empty() || c.length <= 0.0)
            return;
        int lo = 127, hi = 0;
        for (const auto& n : c.notes)
        {
            lo = juce::jmin(lo, n.pitch);
            hi = juce::jmax(hi, n.pitch);
        }
        const float rows = (float) juce::jmax(12, hi - lo + 1), rowH = r.getHeight() / rows;
        const float base = r.getBottom() - (rows - (float) (hi - lo + 1)) * 0.5f * rowH;
        g.setColour(Palette::accent);
        const double step = c.patternLength > 0.0 ? c.patternLength : c.length;
        for (double from = 0.0; from < c.length - 1.0e-9; from += juce::jmax(0.25, step))
            for (const auto& n : c.notes)
            {
                const double start = from + n.start, end = juce::jmin(c.length, start + n.length);
                if (end <= start)
                    continue;
                g.fillRect(r.getX() + (float) (start / c.length) * r.getWidth(), base - (float) (n.pitch - lo + 1) * rowH,
                           juce::jmax(2.0f, (float) ((end - start) / c.length) * r.getWidth() - 1.0f), juce::jmax(2.0f, rowH - 0.5f));
            }
    }

    const std::vector<Melody>& list;
    DockButton dockButton, floatButton;
    juce::TextButton closeButton, recordButton { "Record" };
    bool right = true, dragging = false;
    double barBeats = 4.0;
    int scrollY = 0, hover = -1, pressed = -1, playing = -1;
    bool marking = false;
    int moveTo = -1;
    bool overHeading = false;
    juce::String moveCategory;
    double position = -1.0;
};
