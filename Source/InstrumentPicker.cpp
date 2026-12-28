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
            moveSideways(k == juce::KeyPress::rightKey ? 1 : -1);
            return true;
        }
        return false;
    };
    addAndMakeVisible(editor);
    pinButton.setMouseClickGrabsKeyboardFocus(false);
    pinButton.onClick = [this] { if (auto pin = onPin) pin(); };
    addChildComponent(pinButton);
    bottomButton.setMouseClickGrabsKeyboardFocus(false);
    bottomButton.onClick = [this] { if (auto pin = onPinBottom) pin(); };
    addChildComponent(bottomButton);
    closeButton.setButtonText(juce::String::charToString(0x00d7));
    closeButton.setTooltip("Close the list");
    closeButton.setMouseClickGrabsKeyboardFocus(false);
    closeButton.onClick = [this] { if (auto shut = onCloseButton) shut(); };
    addChildComponent(closeButton);
    setVisible(false);
}

void InstrumentPicker::open(std::vector<Item> newItems, int currentId, std::function<void(int)> onChoose,
                            const juce::String& placeholder, bool inColumns)
{
    const bool update = docked && isVisible();   // the docked list shows another track or choice: keep the search and the place
    const auto search = update ? editor.getText() : juce::String();
    const int place = scrollY;
    columns = inColumns;
    currentChoice = currentId;
    items = std::move(newItems);
    shown.clear();   // (it pointed into the old items, and resized() below lays out what it lists)
    chooseCallback = std::move(onChoose);
    if (! update)
        cancelAudition();
    lastNotified = -2;
    editor.setTextToShowWhenEmpty(placeholder, dim);
    editor.setText(search, false);
    headerH = searchable ? 54 : 8;
    editor.setReadOnly(! searchable);   // (without a search field it stays, out of sight, to take the keys)
    pinButton.setVisible(onPin != nullptr);
    const bool atRight = docked && ! atBottom && ! floating, below = docked && atBottom && ! floating;
    pinButton.set(atRight ? DockButton::Icon::undock : DockButton::Icon::right);
    pinButton.setTooltip(atRight ? "Undock: make the list a window of its own" : "Dock right: show this list at the right side of the window");
    bottomButton.setVisible(onPinBottom != nullptr);
    bottomButton.set(below ? DockButton::Icon::undock : DockButton::Icon::bottom);
    bottomButton.setTooltip(below ? "Undock: make the list a window of its own" : "Dock bottom: show this list at the bottom of the window");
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
    auditionId = canTry && canTry(id) ? id : -1;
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
    int maxH = columns ? columnsMaxH : maxHeight;
    if (auto* p = getParentComponent())
        maxH = juce::jmin(maxH, juce::jmax(200, p->getHeight() - 16));
    if (columns && ! docked)   // as few columns as show everything, four at least
    {
        const int room = getParentComponent() != nullptr ? getParentWidth() - 16 : 4 * popupColumnW + 12;
        for (int n = 4; n <= 6; ++n)
        {
            setSize(juce::jmin(room, n * popupColumnW + 12), getHeight());
            layoutBlocks(19);
            if (headerH + contentH + 10 <= maxH)
                break;
        }
        setSize(getWidth(), juce::jmin(maxH, headerH + juce::jmax(rowH, contentH) + 10));
    }
    layoutLines();
    if (! columns && ! docked)   // (docked: the window decides the size)
        setSize(getWidth(), juce::jmin(maxH, headerH + juce::jmax(rowH, contentH) + 10));
    if (auto* p = getParentComponent(); p != nullptr && ! docked)   // stay inside the window
        setTopLeftPosition(juce::jlimit(0, juce::jmax(0, p->getWidth() - getWidth()), getX()),
                           juce::jlimit(0, juce::jmax(0, p->getHeight() - getHeight()), getY()));
    repaint();
}

void InstrumentPicker::layoutBlocks(int h)
{
    lines.clear();
    blocks.clear();
    const int headingH = h + 3, columnsNow = columnCount(), w = (getWidth() - 12) / columnsNow;
    std::vector<std::pair<int, int>> ranges;   // the rows of each block in `shown`
    std::vector<float> heights;
    for (int i = 0; i < (int) shown.size(); ++i)
    {
        if (ranges.empty() || groupOf(i) != groupOf(i - 1))
            ranges.push_back({ i, i });
        ranges.back().second = i + 1;
    }
    for (const auto& r : ranges)
        heights.push_back((float) (headingH + (r.second - r.first) * h) + CategoryBlocks::pad);
    float tallest = 0.0f;
    const auto places = CategoryBlocks::pack(heights, columnsNow, tallest);
    for (size_t b = 0; b < ranges.size(); ++b)
    {
        const int x = 6 + places[b].column * w;
        int y = juce::roundToInt(places[b].y);
        blocks.push_back({ { x, y, w - 6, juce::roundToInt(heights[b]) }, groupOf(ranges[b].first), headingH });
        lines.push_back({ -1, y, headingH, groupOf(ranges[b].first), x, w - 6 });
        y += headingH;
        for (int i = ranges[b].first; i < ranges[b].second; ++i, y += h)
            lines.push_back({ i, y, h, {}, x + 3, w - 12 });
    }
    contentH = juce::roundToInt(tallest);
}

void InstrumentPicker::layoutLines()
{
    if (columns)
    {
        // The tallest rows with which everything is seen at once; if none does it, the blocks scroll.
        for (int h = highRow; h >= lowRow; --h)
        {
            layoutBlocks(h);
            if (contentH <= listHeight())
                return;
        }
        layoutBlocks(19);
        return;
    }
    blocks.clear();
    lines.clear();
    int y = 0;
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

void InstrumentPicker::moveSideways(int step)
{
    const Line* from = nullptr;
    for (const auto& l : lines)
        if (l.item == highlight)
            from = &l;
    if (from == nullptr)
        return;
    const Line* best = nullptr;   // in the next column that has entries, the one nearest in height
    for (const auto& l : lines)
        if (l.item >= 0 && (l.x - from->x) * step > 0
            && (best == nullptr || (l.x - best->x) * step < 0 || (l.x == best->x && std::abs(l.y - from->y) < std::abs(best->y - from->y))))
            best = &l;
    if (best != nullptr)
        highlight = best->item;
    rowLit = true;
    ensureHighlightVisible();
    if (auditions)
        audition(highlight);
    repaint();
}

int InstrumentPicker::rowAt(int x, int y) const
{
    const int yy = y - headerH + scrollY;
    for (auto& l : lines)
        if (l.item >= 0 && yy >= l.y && yy < l.y + l.h && (! columns || (x >= l.x && x < l.x + l.w)))
            return l.item;
    return -1;
}

void InstrumentPicker::ensureHighlightVisible()
{
    for (auto& l : lines)
        if (l.item == highlight)
        {
            const int top = juce::jmax(0, l.y - (columns ? l.h : 0));   // (in columns: with the line above, often the type's name)
            if (top < scrollY) scrollY = top;
            if (l.y + l.h > scrollY + listHeight()) scrollY = l.y + l.h - listHeight();
            if (highlight == 0) scrollY = 0;   // the heading comes into view too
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
    const int pinW = onPin != nullptr ? 28 : 0, lowW = onPinBottom != nullptr ? 28 : 0, closeW = onCloseButton != nullptr ? 28 : 0;
    const int count = (pinW > 0) + (lowW > 0) + (closeW > 0);
    const int buttonsW = pinW + lowW + closeW + juce::jmax(0, count - 1) * 4;
    editor.setBounds(12, searchable ? 12 : -40, juce::jmax(120, (getWidth() - 24 - buttonsW) / 2), 30);
    int x = getWidth() - 12 - buttonsW;
    pinButton.setBounds(x, 16, pinW, 22);
    x += pinW > 0 ? pinW + 4 : 0;
    bottomButton.setBounds(x, 16, lowW, 22);
    closeButton.setBounds(getWidth() - 12 - closeW, 16, closeW, 22);
    if (columns)
        layoutLines();   // (another width or height: other columns)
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
    if (docked || rowLit)   // (docked: the repaint also ends what was being tried out)
    {
        rowLit = false;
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
    if (e.y >= headerH)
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
    if (auditions && ! onResizeEdge(e.x) && e.y >= headerH && ! e.mods.isPopupMenu())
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

    if (columns && searchable)   // a line ends the search field's part
    {
        g.setColour(edge.withAlpha(0.6f));
        g.fillRect(1.0f, (float) headerH - 7.0f, (float) getWidth() - 2.0f, 1.0f);
    }

    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(0, headerH, getWidth(), getHeight() - headerH - 6);
    if (columns)
        for (const auto& b : blocks)
            CategoryBlocks::paintBlock(g, b.area.translated(0, headerH - scrollY).toFloat(), (float) b.headingH, b.name, Palette::fs(12.0f));

    for (auto& l : lines)
    {
        const int y = headerH + l.y - scrollY;
        if (y + l.h < headerH || y > getHeight())
            continue;
        if (l.item < 0)
        {
            if (columns)
                continue;   // (the block has drawn its name)
            g.setColour(Palette::accent);
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(11.5f), juce::Font::bold)));
            g.drawText(l.title.toUpperCase(), 16, y + 4, getWidth() - 32, 16, juce::Justification::left);
            continue;
        }
        const auto& item = items[(size_t) shown[(size_t) l.item]];
        const juce::Rectangle<int> r(columns ? l.x : 6, y, columns ? l.w : getWidth() - 12, l.h - (columns ? 1 : 2));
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
        const float nameSize = Palette::fs(columns ? 12.5f : 15.0f);
        g.setFont(juce::Font(juce::FontOptions(nameSize, chosen ? juce::Font::bold : juce::Font::plain)));
        const int textY = item.detail.isEmpty() ? r.getY() + (r.getHeight() - 18) / 2 : r.getY() + 3;
        const bool star = columns && item.group == "Favourites";
        g.drawFittedText(item.name, r.getX() + 8, textY, r.getWidth() - (columns ? (star ? 24 : 10) : 18), 18, juce::Justification::centredLeft, 1, 0.8f);
        if (star)
        {
            juce::Path p;
            p.addStar({ (float) r.getRight() - 10.0f, (float) r.getCentreY() }, 5, 2.4f, 5.2f);
            g.setColour(CategoryBlocks::colourOf(item.group));
            g.fillPath(p);
        }
        if (item.chipEnv)
        {
            const float nameW = juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(nameSize, chosen ? juce::Font::bold : juce::Font::plain)), item.name);
            const juce::Rectangle<float> chip(juce::jmin((float) r.getX() + 20.0f + nameW, (float) r.getRight() - 30.0f), (float) textY + 2.0f, 30.0f, 14.0f);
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
