#include "InstrumentPicker.h"
#include "Palette.h"
#include <algorithm>
#include <cmath>

namespace
{
    const juce::Colour& panel   = Palette::panel;
    const juce::Colour& edge    = Palette::panelEdge;
    const juce::Colour& text    = Palette::text;
    const juce::Colour& dim     = Palette::dim;
    const juce::Colour& hilite  = Palette::highlight;
}

void InstrumentPicker::applyColours()
{
    editor.setColour(juce::TextEditor::backgroundColourId, Palette::bg);
    editor.setColour(juce::TextEditor::textColourId, text);
    editor.setColour(juce::TextEditor::outlineColourId, edge);
    editor.setColour(juce::TextEditor::focusedOutlineColourId, Palette::accent);
}

InstrumentPicker::InstrumentPicker()
{
    setSize(380, 160);

    applyColours();
    editor.setFont(juce::FontOptions(Palette::fs(13.0f)));   // as the entries of the list
    editor.setJustification(juce::Justification::centredLeft);
    editor.setIndents(8, 0);
    editor.onTextChange = [this] { refilter(); };
    editor.onKey = [this](const juce::KeyPress& k)
    {
        if (k == juce::KeyPress::escapeKey)  { if (! docked) close(); else if (onClosed) onClosed(); return true; }
        if (k == juce::KeyPress::returnKey)  { if (rowLit) choose(highlight); return true; }   // only what is seen to be marked
        if (k == juce::KeyPress::downKey)    { if (!shown.empty() && rowLit) highlight = (highlight + 1) % (int) shown.size(); rowLit = true; ensureHighlightVisible(); if (auditions) audition(highlight); repaint(); return true; }
        if (k == juce::KeyPress::upKey)      { if (!shown.empty() && rowLit) highlight = (highlight + (int) shown.size() - 1) % (int) shown.size(); rowLit = true; ensureHighlightVisible(); if (auditions) audition(highlight); repaint(); return true; }
        if (columns && editor.isEmpty() && !shown.empty() && (k == juce::KeyPress::leftKey || k == juce::KeyPress::rightKey))
        {
            const auto all = groups();
            const int at = (int) (std::find(all.begin(), all.end(), groupOf(highlight)) - all.begin());
            const int step = k == juce::KeyPress::rightKey ? 1 : (int) all.size() - 1;
            highlightGroup(all[(size_t) ((at + step) % (int) all.size())]);
            rowLit = true;
            return true;
        }
        return false;
    };
    addAndMakeVisible(editor);
    pinButton.setMouseClickGrabsKeyboardFocus(false);
    pinButton.onClick = [this] { if (auto pin = onPin) pin(); };
    addChildComponent(pinButton);
    closeButton.setButtonText(juce::String::charToString(0x00d7));
    closeButton.setTooltip("Close the list");
    closeButton.setMouseClickGrabsKeyboardFocus(false);
    closeButton.onClick = [this] { if (auto shut = onCloseButton) shut(); };
    addChildComponent(closeButton);
    setVisible(false);
}

void InstrumentPicker::open(std::vector<Item> newItems, int currentId, std::function<void(int)> onChoose,
                            const juce::String& placeholder, bool twoColumns)
{
    const bool update = docked && isVisible();   // the docked list shows another track or choice: keep the search and the place
    const auto search = update ? editor.getText() : juce::String();
    const int place = scrollY;
    columns = twoColumns;
    currentChoice = currentId;
    items = std::move(newItems);
    chooseCallback = std::move(onChoose);
    if (! update)
        cancelAudition();
    lastNotified = -2;
    editor.setTextToShowWhenEmpty(placeholder, dim);
    editor.setText(search, false);
    headerH = searchable ? 54 : 8;
    editor.setReadOnly(! searchable);   // (without a search field it stays, out of sight, to take the keys)
    pinButton.setVisible(onPin != nullptr);
    pinButton.set(docked ? DockButton::Icon::undock : DockButton::Icon::right);
    pinButton.setTooltip(docked ? "Undock: show the list under the track header again" : "Dock right: show this list at the right side of the window");
    closeButton.setVisible(onCloseButton != nullptr);
    resized();
    refilter();
    for (int i = 0; i < (int) shown.size(); ++i)
        if (items[(size_t) shown[(size_t) i]].id == currentId)
            highlight = i;   // start on the current choice
    ensureHighlightVisible();
    if (update)
    {
        scrollY = juce::jlimit(0, juce::jmax(0, contentH - listHeight()), place);
        ensureHighlightVisible();
    }
    setVisible(true);
    if (auditions)
        startTimerHz(30);
    else
        stopTimer();
    if (! docked)
    {
        toFront(false);
        editor.grabKeyboardFocus();
    }
    repaint();
}

void InstrumentPicker::notifyHighlight(bool closing)
{
    int id = -1;
    if (auditions)
        id = closing ? -1 : auditionId;   // the clicked one, wherever the mouse is
    else
    {
        if (docked && ! isMouseOver(true) && ! editor.hasKeyboardFocus(true))
            closing = true;   // nobody is browsing: nothing is tried out
        if (!closing && highlight >= 0 && highlight < (int) shown.size())
            id = items[(size_t) shown[(size_t) highlight]].id;
    }
    if (id == lastNotified)
        return;
    lastNotified = id;
    if (onHighlight)
        onHighlight(id);
}

void InstrumentPicker::close()
{
    if (!isVisible())
        return;
    notifyHighlight(true);
    auditionId = -1;
    stopTimer();
    lastNotified = -2;
    hoverGroup = -1;
    setVisible(false);
    if (onClosed)
        onClosed();
}

void InstrumentPicker::audition(int row)
{
    if (row < 0 || row >= (int) shown.size())
        return;
    highlight = row;
    const int id = items[(size_t) shown[(size_t) row]].id;
    auditionId = id < 100 ? id : -1;
    notifyHighlight();
    repaint();
}

void InstrumentPicker::cancelAudition()
{
    if (auditionId < 0)
        return;
    auditionId = -1;
    notifyHighlight();
    repaint();
}

void InstrumentPicker::paintBars(juce::Graphics& g, juce::Rectangle<int> r) const
{
    const float loud = juce::jlimit(0.0f, 1.0f, std::sqrt(level ? level() : 0.0f) * 1.5f);
    const double time = juce::Time::getMillisecondCounterHiRes() * 0.001;
    g.setColour(Palette::accent);
    for (int b = 0; b < 4; ++b)
    {
        const float wave = 0.55f + 0.45f * (float) std::sin(time * (9.0 + 2.3 * b) + b * 1.9);
        const float h = 3.0f + ((float) r.getHeight() - 7.0f) * loud * wave;
        g.fillRect((float) r.getRight() - 36.0f + (float) b * 5.0f, (float) r.getBottom() - 3.0f - h, 3.0f, h);
    }
}

void InstrumentPicker::refilter()
{
    const auto words = juce::StringArray::fromTokens(editor.getText().toLowerCase(), " ", "");
    shown.clear();
    for (int i = 0; i < (int) items.size(); ++i)
    {
        const auto hay = (items[(size_t) i].name + " " + items[(size_t) i].keywords + " " + items[(size_t) i].group).toLowerCase();
        bool all = true;
        for (auto& w : words)
            if (!hay.contains(w)) { all = false; break; }
        if (all)
            shown.push_back(i);
    }

    // Keep the groups together, in the order they first appear.
    std::vector<juce::String> order;
    for (int i : shown)
        if (std::find(order.begin(), order.end(), items[(size_t) i].group) == order.end())
            order.push_back(items[(size_t) i].group);
    std::stable_sort(shown.begin(), shown.end(), [&](int a, int b)
    {
        const auto ia = std::find(order.begin(), order.end(), items[(size_t) a].group) - order.begin();
        const auto ib = std::find(order.begin(), order.end(), items[(size_t) b].group) - order.begin();
        return ia < ib;
    });

    highlight = 0;
    rowLit = ! editor.isEmpty();   // a search marks its first hit (Enter takes it); otherwise only the mouse or the keys do
    scrollY = 0;
    listedGroup = {};
    layoutLines();
    int wanted = contentH;
    if (columns)   // room for the longest type, so the panel keeps its size while the types are browsed
    {
        const auto all = groups();
        int longest = editor.isEmpty() ? 0 : (int) shown.size();
        if (editor.isEmpty())
            for (const auto& g : all)
                longest = juce::jmax(longest, (int) std::count_if(shown.begin(), shown.end(), [&](int i) { return items[(size_t) i].group == g; }));
        wanted = juce::jmax(longest * slimH + (editor.isEmpty() ? headingH : 0), (int) all.size() * slimH);
    }
    int maxH = maxHeight;
    if (auto* p = getParentComponent())
        maxH = juce::jmin(maxHeight, juce::jmax(200, p->getHeight() - 16));
    if (! docked)   // (docked: the window decides the size)
        setSize(getWidth(), juce::jmin(maxH, headerH + juce::jmax(rowH, wanted) + 10));
    if (auto* p = getParentComponent(); p != nullptr && ! docked)   // stay inside the window
        setTopLeftPosition(getX(), juce::jlimit(0, juce::jmax(0, p->getHeight() - getHeight()), getY()));
    repaint();
}

void InstrumentPicker::layoutLines()
{
    lines.clear();
    int y = 0;
    if (columns)
    {
        const bool searching = !editor.isEmpty();
        const bool any = highlight >= 0 && highlight < (int) shown.size();
        const auto group = any && !searching ? groupOf(highlight) : juce::String();
        if (group != listedGroup)
            scrollY = 0;
        listedGroup = group;
        if (group.isNotEmpty())   // the heading over the entries (not while searching)
        {
            lines.push_back({ -1, y, headingH, group });
            y += headingH;
        }
        for (int i = 0; i < (int) shown.size(); ++i)
            if (searching || groupOf(i) == group)
            {
                lines.push_back({ i, y, slimH, {} });
                y += slimH;
            }
        contentH = y;
        return;
    }
    juce::String lastGroup = "\x01";
    for (int i = 0; i < (int) shown.size(); ++i)
    {
        const auto& g = items[(size_t) shown[(size_t) i]].group;
        if (g.isNotEmpty() && g != lastGroup)
        {
            lines.push_back({ -1, y, groupH, g });
            y += groupH;
        }
        lastGroup = g;
        const int hh = items[(size_t) shown[(size_t) i]].detail.isEmpty() ? compactH : rowH;   // no subtitle: a slimmer row
        lines.push_back({ i, y, hh, {} });
        y += hh;
    }
    contentH = y;
}

std::vector<juce::String> InstrumentPicker::groups() const
{
    std::vector<juce::String> all;
    for (int i = 0; i < (int) shown.size(); ++i)
        if (std::find(all.begin(), all.end(), groupOf(i)) == all.end())
            all.push_back(groupOf(i));
    return all;
}

int InstrumentPicker::groupAt(int x, int y) const
{
    if (!columns || x >= leftW || y < headerH)
        return -1;
    const int i = (y - headerH) / slimH;
    return i < (int) groups().size() ? i : -1;
}

// Moves to a type: its current choice if it is in there, else its first entry.
void InstrumentPicker::highlightGroup(const juce::String& group)
{
    int to = -1;
    for (int i = 0; i < (int) shown.size(); ++i)
        if (groupOf(i) == group && (to < 0 || items[(size_t) shown[(size_t) i]].id == currentChoice))
            to = i;
    if (to < 0)
        return;
    highlight = to;   // (it only says which type is listed)
    rowLit = false;
    ensureHighlightVisible();
    repaint();
}

int InstrumentPicker::rowAt(int x, int y) const
{
    if (x < listLeft())
        return -1;
    const int yy = y - headerH + scrollY;
    for (auto& l : lines)
        if (l.item >= 0 && yy >= l.y && yy < l.y + l.h)
            return l.item;
    return -1;
}

void InstrumentPicker::ensureHighlightVisible()
{
    if (columns)
        layoutLines();   // the right column follows the highlight
    for (auto& l : lines)
        if (l.item == highlight)
        {
            // include the heading above the first entry of a group
            const int top = l.y > 0 ? l.y - 0 : 0;
            if (top < scrollY) scrollY = top;
            if (l.y + l.h > scrollY + listHeight()) scrollY = l.y + l.h - listHeight();
            if (highlight == 0 || (columns && l.y <= headingH)) scrollY = 0;   // the heading comes into view too
        }
    scrollY = juce::jlimit(0, juce::jmax(0, contentH - listHeight()), scrollY);
}

void InstrumentPicker::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    scrollY = juce::jlimit(0, juce::jmax(0, contentH - listHeight()), scrollY - (int) (w.deltaY * 220.0f));
    repaint();
}

void InstrumentPicker::choose(int row)
{
    if (row < 0 || row >= (int) shown.size())
        return;
    const int id = items[(size_t) shown[(size_t) row]].id;
    auto callback = chooseCallback;
    cancelAudition();
    if (docked)
    {
        currentChoice = id;
        if (onClosed)
            onClosed();   // the keyboard goes back to the window
    }
    else
        close();
    if (callback)
        callback(id);
}

void InstrumentPicker::resized()
{
    // "Dock right" / "Undock" and the x side by side at the top right (as in the Sound view), level with the search field.
    const int pinW = onPin != nullptr ? 28 : 0, closeW = onCloseButton != nullptr ? 28 : 0;
    const int buttonsW = pinW + closeW + (pinW > 0 && closeW > 0 ? 4 : 0);
    editor.setBounds(12, searchable ? 12 : -40, juce::jmax(120, (getWidth() - 24 - buttonsW) / 2), 30);
    pinButton.setBounds(getWidth() - 12 - buttonsW, 16, pinW, 22);
    closeButton.setBounds(getWidth() - 12 - closeW, 16, closeW, 22);
    if (docked)
        scrollY = juce::jlimit(0, juce::jmax(0, contentH - listHeight()), scrollY);
}

void InstrumentPicker::mouseDrag(const juce::MouseEvent& e)
{
    if (resizeFrom > 0 && onResize)
        onResize(resizeFrom - (e.getScreenX() - e.getMouseDownScreenX()));
}

void InstrumentPicker::mouseMove(const juce::MouseEvent& e)
{
    setMouseCursor(onResizeEdge(e.x) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    if (onResizeEdge(e.x))
        return;
    const int g = groupAt(e.x, e.y);
    if (g != hoverGroup)
    {
        hoverGroup = g;
        repaint();
    }
    if (g >= 0)
        return;
    const int row = rowAt(e.x, e.y);
    const bool on = e.y >= headerH && row >= 0;
    if (on ? row != highlight || ! rowLit : rowLit)
    {
        if (on)
            highlight = row;
        rowLit = on;
        repaint();
    }
}

void InstrumentPicker::mouseExit(const juce::MouseEvent&)
{
    if (docked || rowLit || hoverGroup >= 0)   // (docked: the repaint also ends what was being tried out)
    {
        rowLit = false;
        hoverGroup = -1;
        repaint();
    }
}

void InstrumentPicker::mouseDown(const juce::MouseEvent& e)
{
    resizeFrom = 0;
    if (onResizeEdge(e.x))
    {
        resizeFrom = getWidth();
        return;
    }
    if (const int g = groupAt(e.x, e.y); g >= 0)
        highlightGroup(groups()[(size_t) g]);
    else if (e.y >= headerH)
    {
        const int row = rowAt(e.x, e.y);
        if (e.mods.isPopupMenu() && row >= 0 && row < (int) shown.size() && onRightClick && onRightClick(items[(size_t) shown[(size_t) row]].id))
            return;
        if (! auditions)
            choose(row);
        else if (row >= 0)
        {
            audition(row);
            if (onClosed)
                onClosed();   // the keyboard goes back to the window, so that its keys play
        }
    }
}

void InstrumentPicker::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (auditions && ! onResizeEdge(e.x) && e.y >= headerH && groupAt(e.x, e.y) < 0 && ! e.mods.isPopupMenu())
        choose(rowAt(e.x, e.y));
}

void InstrumentPicker::paint(juce::Graphics& g)
{
    notifyHighlight();   // (called here so that every way of moving the highlight is covered)
    if (docked)   // flush, with the same plain frame as the Sound view below it
    {
        g.fillAll(Palette::rowWhite);
        g.setColour(edge);
        g.drawRect(getLocalBounds(), 1);
    }
    else
    {
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRoundedRectangle(getLocalBounds().toFloat().translated(0.0f, 3.0f), 8.0f);
        g.setColour(Palette::rowWhite);   // the lighter of the note grid's row colours
        g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 8.0f);
        g.setColour(edge);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 8.0f, 1.0f);
    }

    if (shown.empty())
    {
        g.setColour(dim);
        g.setFont(Palette::fs(14.0f));
        g.drawText("No match", 16, headerH, getWidth() - 32, rowH, juce::Justification::centredLeft);
        return;
    }

    if (columns)   // the types stand on a slightly darker ground, under a line that ends the search field's part
    {
        const float top = searchable ? (float) headerH - 6.0f : 1.0f;
        juce::Path ground;
        ground.addRoundedRectangle(1.0f, top, (float) leftW - 1.0f, (float) getHeight() - top - 1.0f,
                                   7.0f, 7.0f, false, false, ! docked, false);
        g.setColour(juce::Colours::black.withAlpha(Palette::lightTheme ? 0.05f : 0.18f));
        g.fillPath(ground);
        if (searchable)
        {
            g.setColour(edge.withAlpha(0.6f));
            g.fillRect(1.0f, top - 1.0f, (float) getWidth() - 2.0f, 1.0f);
        }
    }

    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(0, headerH, getWidth(), getHeight() - headerH - 6);
    if (columns)
    {
        const auto all = groups();
        const auto current = highlight >= 0 && highlight < (int) shown.size() ? groupOf(highlight) : juce::String();
        juce::String activeGroup, playingGroup;
        for (const auto& it : items)
        {
            if (it.id == currentChoice)
                activeGroup = it.group;
            if (auditions && sounding() && it.id == (auditionId >= 0 ? auditionId : currentChoice) && it.group != "Favourites")
                playingGroup = it.group;   // the type of what is heard now
        }
        for (int i = 0; i < (int) all.size(); ++i)
        {
            const juce::Rectangle<int> r(6, headerH + i * slimH, leftW - 10, slimH - 1);
            const bool on = all[(size_t) i] == current;
            if (on || i == hoverGroup)
            {
                g.setColour(hilite.withAlpha(on ? 0.45f : 0.18f));
                g.fillRoundedRectangle(r.toFloat(), 4.0f);
            }
            g.setColour(on ? Palette::accent : text.withAlpha(0.78f));   // pink only for the one that is open
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(13.0f), on ? juce::Font::bold : juce::Font::plain)));   // the size of the names
            g.drawText(all[(size_t) i], r.reduced(8, 0), juce::Justification::centredLeft);
            if (all[(size_t) i] == playingGroup)
                paintBars(g, r.withTrimmedRight(-14));
            else if (all[(size_t) i] == activeGroup && ! on)   // the type of the instrument in use, while another one is open
            {
                g.setColour(Palette::accent);
                g.fillEllipse((float) r.getRight() - 9.0f, (float) r.getCentreY() - 2.5f, 5.0f, 5.0f);
            }
        }
    }

    for (auto& l : lines)
    {
        const int y = headerH + l.y - scrollY;
        if (y + l.h < headerH || y > getHeight())
            continue;
        if (l.item < 0)
        {
            if (columns)
            {
                g.setColour(dim);
                g.setFont(Palette::fs(11.0f));
                g.drawText(l.title, listLeft() + 16, y, getWidth() - listLeft() - 24, l.h - 2, juce::Justification::centredLeft);
                continue;
            }
            g.setColour(Palette::accent);
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(11.5f), juce::Font::bold)));
            g.drawText(l.title.toUpperCase(), 16, y + 4, getWidth() - 32, 16, juce::Justification::left);
            continue;
        }
        const auto& item = items[(size_t) shown[(size_t) l.item]];
        const juce::Rectangle<int> r(listLeft() + 6, y, getWidth() - listLeft() - 12, l.h - (columns ? 1 : 2));
        if (l.item == highlight && rowLit)
        {
            g.setColour(hilite.withAlpha(auditions ? 0.25f : 0.4f));   // (fainter than the chosen one and the one tried out)
            g.fillRoundedRectangle(r.toFloat(), 5.0f);
        }
        if (auditionId >= 0 && item.id == auditionId)   // tried out: bars that move while it sounds
        {
            g.setColour(hilite);
            g.fillRoundedRectangle(r.toFloat(), 5.0f);
            paintBars(g, r);
        }
        const bool chosen = item.id == currentChoice;
        if (chosen)   // the instrument in use stays marked, wherever the mouse is: filled, with a pink bar at its left
        {
            juce::Path fill;
            fill.addRoundedRectangle((float) r.getX(), (float) r.getY(), (float) r.getWidth(), (float) r.getHeight(),
                                     5.0f, 5.0f, false, true, false, true);
            if (auditionId < 0 || item.id != auditionId)   // (tried out: it has its fill already, under the bars)
            {
                g.setColour(hilite.withAlpha(0.6f));
                g.fillPath(fill);
            }
            g.setColour(Palette::accent);
            g.fillRect(r.getX(), r.getY(), 3, r.getHeight());
        }
        g.setColour(text);
        const float nameSize = Palette::fs(columns ? 13.0f : 15.0f);
        g.setFont(juce::Font(juce::FontOptions(nameSize, chosen ? juce::Font::bold : juce::Font::plain)));
        const int textY = item.detail.isEmpty() ? r.getY() + (r.getHeight() - 18) / 2 : r.getY() + 3;
        g.drawText(item.name, r.getX() + 10, textY, r.getWidth() - 20, 18, juce::Justification::left);
        if (item.chipEnv)
        {
            const float nameW = juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(nameSize, chosen ? juce::Font::bold : juce::Font::plain)), item.name);
            const juce::Rectangle<float> chip((float) r.getX() + 26.0f + nameW, (float) textY + 2.0f, 30.0f, 14.0f);
            g.setColour(Palette::accent);
            g.fillRoundedRectangle(chip, 3.0f);
            g.setColour(Palette::bg);
            g.setFont(Palette::fs(10.0f));
            g.drawText("ENV", chip, juce::Justification::centred);
        }
        if (item.detail.isNotEmpty())
        {
            g.setColour(dim);
            g.setFont(Palette::fs(11.5f));
            g.drawText(item.detail, r.getX() + 10, r.getY() + 20, r.getWidth() - 20, 14, juce::Justification::left);
        }
    }

    // scroll bar when the list is longer than the window
    if (contentH > listHeight())
    {
        const float trackH = (float) listHeight();
        const float thumbH = juce::jmax(24.0f, trackH * (float) listHeight() / (float) contentH);
        const float thumbY = (float) headerH + (trackH - thumbH) * (float) scrollY / (float) (contentH - listHeight());
        g.setColour(dim.withAlpha(0.45f));
        g.fillRoundedRectangle((float) getWidth() - 7.0f, thumbY, 3.0f, thumbH, 1.5f);
    }
}
