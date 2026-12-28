#pragma once

#include <algorithm>
#include <functional>
#include <set>
#include <juce_gui_basics/juce_gui_basics.h>
#include "CategoryBlocks.h"
#include "InstrumentPicker.h"
#include "MelodyRecorder.h"
#include "Palette.h"

// A button with a picture in place of words; the words are its tooltip.
struct RecorderButton : juce::TextButton
{
    enum class Icon { record, more, play, stop, click, save, cut, remove, undo, add };

    void set(Icon i, const juce::String& tip)
    {
        icon = i;
        setTooltip(tip);
        setTitle(tip);
        repaint();
    }

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        getLookAndFeel().drawButtonBackground(g, *this, findColour(juce::TextButton::buttonColourId), hover, down);
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre(16.0f, 16.0f);
        const auto ink = Palette::text.withMultipliedAlpha(isEnabled() ? 1.0f : 0.35f);
        g.setColour(ink);
        if (icon == Icon::record)
        {
            g.setColour(Palette::recording);
            g.fillEllipse(r.reduced(2.0f));
        }
        else if (icon == Icon::more)   // a record dot and a plus: more of it
        {
            g.setColour(Palette::recording.withMultipliedAlpha(isEnabled() ? 1.0f : 0.35f));
            g.fillEllipse(r.getX() - 1.0f, r.getCentreY() - 5.0f, 10.0f, 10.0f);
            g.setColour(ink);
            g.fillRect(r.getRight() - 6.0f, r.getCentreY() - 1.0f, 8.0f, 2.0f);
            g.fillRect(r.getRight() - 3.0f, r.getCentreY() - 4.0f, 2.0f, 8.0f);
        }
        else if (icon == Icon::play)
        {
            juce::Path p;
            p.addTriangle(r.getX() + 3.0f, r.getY() + 1.0f, r.getRight() - 1.0f, r.getCentreY(), r.getX() + 3.0f, r.getBottom() - 1.0f);
            g.fillPath(p);
        }
        else if (icon == Icon::stop)
            g.fillRect(r.reduced(3.0f));
        else if (icon == Icon::click)   // a metronome: its case and the swinging arm
        {
            juce::Path p;
            p.addQuadrilateral(r.getX() + 5.0f, r.getY(), r.getRight() - 5.0f, r.getY(), r.getRight() - 1.0f, r.getBottom(), r.getX() + 1.0f, r.getBottom());
            g.strokePath(p, juce::PathStrokeType(1.4f));
            g.drawLine(r.getCentreX(), r.getBottom() - 4.0f, r.getRight(), r.getY() + 2.0f, 1.6f);
            g.fillRect(r.getX() + 3.0f, r.getBottom() - 4.5f, r.getWidth() - 6.0f, 1.4f);
        }
        else if (icon == Icon::cut)   // scissors
        {
            g.drawLine(r.getX() + 3.0f, r.getY(), r.getRight() - 4.0f, r.getBottom() - 5.0f, 1.5f);
            g.drawLine(r.getRight() - 3.0f, r.getY(), r.getX() + 4.0f, r.getBottom() - 5.0f, 1.5f);
            g.drawEllipse(r.getX() + 0.5f, r.getBottom() - 6.0f, 5.0f, 5.0f, 1.3f);
            g.drawEllipse(r.getRight() - 5.5f, r.getBottom() - 6.0f, 5.0f, 5.0f, 1.3f);
        }
        else if (icon == Icon::remove)   // a bin
        {
            g.fillRect(r.getX() + 1.0f, r.getY() + 2.0f, r.getWidth() - 2.0f, 1.6f);
            g.fillRect(r.getCentreX() - 2.5f, r.getY(), 5.0f, 2.0f);
            g.drawRect(r.getX() + 3.0f, r.getY() + 4.5f, r.getWidth() - 6.0f, r.getHeight() - 5.0f, 1.4f);
            g.fillRect(r.getCentreX() - 0.7f, r.getY() + 7.0f, 1.4f, 6.0f);
        }
        else if (icon == Icon::undo)   // an arrow going back
        {
            juce::Path p;
            p.startNewSubPath(r.getX() + 3.0f, r.getY() + 5.0f);
            p.lineTo(r.getX() + 10.0f, r.getY() + 5.0f);
            p.cubicTo(r.getRight() + 1.0f, r.getY() + 5.0f, r.getRight() + 1.0f, r.getBottom() - 1.0f, r.getX() + 8.0f, r.getBottom() - 1.0f);
            g.strokePath(p, juce::PathStrokeType(1.6f));
            juce::Path head;
            head.addTriangle(r.getX(), r.getY() + 5.0f, r.getX() + 5.0f, r.getY() + 1.0f, r.getX() + 5.0f, r.getY() + 9.0f);
            g.fillPath(head);
        }
        else if (icon == Icon::add)   // onto a track: an arrow down into a lane
        {
            g.fillRect(r.getCentreX() - 1.0f, r.getY(), 2.0f, 8.0f);
            juce::Path head;
            head.addTriangle(r.getCentreX() - 4.5f, r.getY() + 6.0f, r.getCentreX() + 4.5f, r.getY() + 6.0f, r.getCentreX(), r.getY() + 11.0f);
            g.fillPath(head);
            g.drawRoundedRectangle(r.getX(), r.getBottom() - 3.5f, r.getWidth(), 3.5f, 1.0f, 1.2f);
        }
        else   // a disk
        {
            juce::Path p;
            p.startNewSubPath(r.getX(), r.getY());
            p.lineTo(r.getRight() - 4.0f, r.getY());
            p.lineTo(r.getRight(), r.getY() + 4.0f);
            p.lineTo(r.getRight(), r.getBottom());
            p.lineTo(r.getX(), r.getBottom());
            p.closeSubPath();
            g.strokePath(p, juce::PathStrokeType(1.4f));
            g.fillRect(r.getX() + 4.0f, r.getY() + 1.0f, 7.0f, 4.0f);
            g.drawRect(r.getX() + 3.0f, r.getBottom() - 7.0f, 10.0f, 7.0f, 1.2f);
        }
    }

    Icon icon = Icon::record;
};

// All instruments at once, under their categories, in as many columns as fit.
class InstrumentOverview : public juce::Component
{
public:
    std::function<void(int)> onChoose;

    void set(std::vector<InstrumentPicker::Item> list)
    {
        items = std::move(list);
        std::stable_sort(items.begin(), items.end(), [](const InstrumentPicker::Item& a, const InstrumentPicker::Item& b)
                         { return a.group.compareIgnoreCase(b.group) < 0; });
        arrange();
    }
    void select(int id)
    {
        if (id != selected)
        {
            selected = id;
            repaint();
        }
    }
    void resized() override { arrange(); }

    void paint(juce::Graphics& g) override
    {
        if (contentH > (float) getHeight())   // (a small window: the wheel scrolls)
        {
            const float thumbH = (float) getHeight() * (float) getHeight() / contentH;
            g.setColour(Palette::dim.withAlpha(0.45f));
            g.fillRoundedRectangle((float) getWidth() - 4.0f, ((float) getHeight() - thumbH) * scroll / (contentH - (float) getHeight()),
                                   3.0f, thumbH, 1.5f);
        }
        g.addTransform(juce::AffineTransform::translation(0.0f, -scroll));
        const float size = Palette::fs(juce::jlimit(9.0f, 11.5f, rowH - 5.0f));
        for (const auto& b : blocks)
            CategoryBlocks::paintBlock(g, b.area, b.headingH, b.name, size);
        for (const auto& c : cells)
        {
            const auto r = c.area;
            const bool chosen = c.item == selected;
            if (chosen || c.item == hover)
            {
                g.setColour(Palette::control.withAlpha(chosen ? 1.0f : 0.45f));
                g.fillRoundedRectangle(r, 3.0f);
            }
            if (chosen)
            {
                g.setColour(Palette::accent);
                g.fillRect(r.getX(), r.getY() + 2.0f, 3.0f, r.getHeight() - 4.0f);
            }
            g.setColour(Palette::text.withMultipliedAlpha(isEnabled() ? 1.0f : 0.4f));
            g.setFont(juce::Font(juce::FontOptions(size, chosen ? juce::Font::bold : juce::Font::plain)));
            g.drawFittedText(c.text, r.withTrimmedLeft(7.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        }
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        scroll = juce::jlimit(0.0f, juce::jmax(0.0f, contentH - (float) getHeight()), scroll - w.deltaY * 220.0f);
        setHover(at(e.position));
        repaint();
    }
    void mouseMove(const juce::MouseEvent& e) override { setHover(at(e.position)); }
    void mouseExit(const juce::MouseEvent&) override { setHover(-1); }
    void mouseDown(const juce::MouseEvent& e) override
    {
        const int id = at(e.position);
        if (id >= 0 && isEnabled() && onChoose)
            onChoose(id);
    }
    void enablementChanged() override { repaint(); }

private:
    struct Cell { juce::Rectangle<float> area; juce::String text; int item = -1; };

    // The tallest rows with which everything fits.
    void arrange()
    {
        if (items.empty() || getWidth() <= 0 || getHeight() <= 0)
            return;
        const int columns = juce::jmax(1, getWidth() / 118);
        const float w = (float) getWidth() / (float) columns;
        std::vector<std::pair<size_t, size_t>> ranges;
        for (size_t i = 0; i < items.size(); ++i)
        {
            if (ranges.empty() || items[i].group != items[i - 1].group)
                ranges.push_back({ i, i });
            ranges.back().second = i + 1;
        }
        std::vector<float> heights(ranges.size());
        std::vector<CategoryBlocks::Place> places;
        for (rowH = 21.0f; ; rowH -= 0.5f)
        {
            for (size_t b = 0; b < ranges.size(); ++b)
                heights[b] = (float) (ranges[b].second - ranges[b].first + 1) * rowH + CategoryBlocks::pad;
            float tallest = 0.0f;
            places = CategoryBlocks::pack(heights, columns, tallest);
            contentH = tallest;
            if (tallest <= (float) getHeight() || rowH <= 11.0f)
                break;
        }
        scroll = juce::jlimit(0.0f, juce::jmax(0.0f, contentH - (float) getHeight()), scroll);
        cells.clear();
        blocks.clear();
        for (size_t b = 0; b < ranges.size(); ++b)
        {
            const float x = (float) places[b].column * w, y = places[b].y;
            blocks.push_back({ { x, y, w - 6.0f, heights[b] }, items[ranges[b].first].group, rowH });
            for (size_t i = ranges[b].first; i < ranges[b].second; ++i)
                cells.push_back({ { x + 3.0f, y + (float) (i - ranges[b].first + 1) * rowH, w - 12.0f, rowH }, items[i].name, items[i].id });
        }
        repaint();
    }
    int at(juce::Point<float> p) const
    {
        for (const auto& c : cells)
            if (c.item >= 0 && c.area.contains(p.translated(0.0f, scroll)))
                return c.item;
        return -1;
    }
    void setHover(int id)
    {
        if (id != hover)
        {
            hover = id;
            repaint();
        }
    }

    std::vector<InstrumentPicker::Item> items;
    std::vector<Cell> cells;
    struct Block { juce::Rectangle<float> area; juce::String name; float headingH = 0.0f; };
    std::vector<Block> blocks;
    float rowH = 18.0f, contentH = 0.0f, scroll = 0.0f;
    int selected = -1, hover = -1;
};

// The popup of the melody recorder: a small track view of one track. It covers the window, so that the project
// cannot be touched by mouse while it is open; the box in the middle is what is seen.
class MelodyRecorderPanel : public juce::Component, private juce::Timer
{
public:
    std::function<void()> onClose, onSave, onRecord, onContinue, onPlay;   // record / continue / play also stop
    std::function<void(int)> onInstrument;                     // another sound was chosen
    std::function<void()> onTempoSet;                          // (the keys belong to the app again)
    void setInstruments(std::vector<InstrumentPicker::Item> items) { overview.set(std::move(items)); }

    explicit MelodyRecorderPanel(MelodyRecorder& r) : recorder(r)
    {
        record.onClick = [this] { commitTempo(); if (onRecord) onRecord(); };
        more.onClick = [this] { commitTempo(); if (onContinue) onContinue(); };
        play.onClick = [this] { commitTempo(); if (onPlay) onPlay(); };
        save.onClick = [this] { if (onSave) onSave(); };
        overview.onChoose = [this](int id) { if (onInstrument) onInstrument(id); };
        addAndMakeVisible(overview);
        tempo.setSliderStyle(juce::Slider::IncDecButtons);
        tempo.setIncDecButtonsMode(juce::Slider::incDecButtonsDraggable_Vertical);
        tempo.setRange(40.0, 240.0, 1.0);
        tempo.setTextValueSuffix(" BPM");
        tempo.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 76, 28);
        tempo.setTooltip("Tempo of the recorder (click the number to type one)");
        tempo.onValueChange = [this]
        {
            recorder.setBpm(tempo.getValue());
            if (onTempoSet)
                onTempoSet();
        };
        addAndMakeVisible(tempo);
        cut.onClick = [this] { cutAtBar(); };
        remove.onClick = [this] { removeSelected(); };
        undo.onClick = [this] { undoStep(false); };
        cut.set(RecorderButton::Icon::cut, "Cut at the position bar (S)");
        remove.set(RecorderButton::Icon::remove, "Remove the selected clip (Del)");
        undo.set(RecorderButton::Icon::undo, "Undo (Ctrl+Z)");
        click.onClick = [this] { clickOn = ! clickOn; recorder.setMetronome(clickOn); refresh(); };
        more.set(RecorderButton::Icon::more, "Continue recording");
        save.set(RecorderButton::Icon::save, "Save to melodies");
        close.setButtonText(juce::String::charToString(0x00d7));
        close.setTooltip("Close (Esc)");
        close.onClick = [this] { if (onClose) onClose(); };
        for (auto* b : buttons())
        {
            b->setWantsKeyboardFocus(false);
            b->setMouseClickGrabsKeyboardFocus(false);
            addAndMakeVisible(b);
        }
        setMouseClickGrabsKeyboardFocus(false);
    }

    // The position bar: where playing starts and where S cuts.
    double barAt() const { return recorder.isPlaying() ? recorder.position() : cursor; }
    void setBar(double beat) { cursor = juce::jlimit(0.0, recorder.length(), beat); }
    // Something else is about to change the clips: a drag ends first (its clip number would no longer fit).
    void endDrag()
    {
        if (grabbed >= 0)
        {
            const int at = recorder.endMove(grabbed);
            if (selected == grabbed)
                selected = at;
        }
        if (grabbed >= 0 || dragging)
            setBar(std::round(cursor * 4.0) / 4.0);
        grabbed = -1;
        dragging = movingClip = false;
    }
    void cutAtBar()
    {
        endDrag();
        if (recorder.cut(barAt()))
        {
            selected = -1;
            refresh();
        }
    }
    void removeSelected()
    {
        endDrag();
        if (recorder.remove(selected))
        {
            selected = -1;
            setBar(cursor);
            refresh();
        }
    }
    void undoStep(bool redo)
    {
        endDrag();
        if (redo ? recorder.redo() : recorder.undo())
        {
            selected = -1;
            setBar(cursor);
            refresh();
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (grabbed >= 0)
        {
            const int at = recorder.endMove(grabbed);
            if (selected == grabbed)
                selected = at;
            grabbed = -1;
            const bool moved = movingClip;
            movingClip = false;
            if (moved)
            {
                dragging = false;
                setBar(cursor);
                refresh();
                return;
            }
        }
        if (! dragging || recorder.isRecording())
            return;
        dragging = false;
        setBar(std::round(cursor * 4.0) / 4.0);   // to a quarter beat
        recorder.seek(cursor);
        repaint(trackArea().withTop(trackArea().getY() - rulerH).expanded(8, 0));
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        dragging = movingClip = false;
        grabbed = -1;
        const auto track = trackArea();
        if (recorder.isRecording() || recorder.clips().empty()
            || ! track.withTop(track.getY() - rulerH).contains(e.getPosition()))
            return;
        dragging = true;
        moveBar(e.x);
        if (e.y >= track.getY())
        {
            selected = -1;
            const double beat = beatAt(e.x);
            const auto& clips = recorder.clips();
            for (int i = 0; i < (int) clips.size(); ++i)
                if (beat >= clips[(size_t) i].start && beat < clips[(size_t) i].start + clips[(size_t) i].length)
                    selected = i;
            if (selected >= 0 && ! e.mods.isPopupMenu())   // on a clip: dragging moves it (the ruler moves the bar)
            {
                grabbed = selected;
                grabOffset = beat - clips[(size_t) selected].start;
            }
        }
        refresh();
        if (e.mods.isPopupMenu() && selected >= 0)
        {
            dragging = false;
            juce::PopupMenu m;
            m.addItem(1, "Cut here (S)");
            m.addItem(2, "Remove clip (Del)");
            m.showMenuAsync(juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<MelodyRecorderPanel>(this)](int id)
            {
                if (safe == nullptr || ! safe->isVisible())
                    return;
                if (id == 1) safe->cutAtBar();
                if (id == 2) safe->removeSelected();
            });
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (grabbed >= 0 && ! recorder.isRecording())
        {
            if (! movingClip && std::abs(e.getDistanceFromDragStartX()) < 4)
                return;
            if (! movingClip)
            {
                // the scale stays as it is while dragging, with at least a bar of room behind the take
                const double bar = barShape().barBeats();
                dragShown = std::ceil((recorder.length() + bar) / (bar * 4.0) - 1.0e-9) * bar * 4.0;
                movingClip = true;
            }
            recorder.moveClip(grabbed, juce::jmin(beatAt(e.x) - grabOffset, dragShown - recorder.clips()[(size_t) grabbed].length));
            repaint(trackArea().withTop(trackArea().getY() - rulerH).expanded(8, 0));
            return;
        }
        if (dragging && ! recorder.isRecording())
        {
            const double was = cursor;
            moveBar(e.x);
            if (cursor != was)   // only the ruler and the track: the rest of the window stays as it is
                repaint(trackArea().withTop(trackArea().getY() - rulerH).expanded(8, 0));
        }
    }

    void opened()
    {
        cursor = 0.0;
        selected = grabbed = -1;
        dragging = movingClip = false;
        tempo.setValue(recorder.bpm(), juce::dontSendNotification);
        recorder.setMetronome(clickOn);
        refresh();
        startTimerHz(30);
    }
    void closed() { stopTimer(); }
    void commitTempo() { tempo.hideTextBox(false); }   // a tempo still being typed counts before something starts

    void refresh()
    {
        record.set(recorder.isRecording() ? RecorderButton::Icon::stop : RecorderButton::Icon::record,
                   recorder.isRecording() ? "Stop (R or Space)" : recorder.hasTake() ? "Record again (R)" : "Record (R)");
        more.setVisible(! recorder.isRecording() && recorder.hasTake());
        play.set(recorder.isPlaying() ? RecorderButton::Icon::stop : RecorderButton::Icon::play, recorder.isPlaying() ? "Stop" : "Play");
        click.set(RecorderButton::Icon::click, clickOn ? "Click is on" : "Click is off");
        if (selected >= (int) recorder.clips().size() || recorder.isRecording())
            selected = -1;
        play.setEnabled(! recorder.isRecording() && recorder.hasTake());
        save.setEnabled(! recorder.isRecording() && recorder.hasTake() && recorder.changed());
        cut.setEnabled(! recorder.isRecording() && ! recorder.clips().empty());
        remove.setEnabled(selected >= 0);
        undo.setEnabled(! recorder.isRecording() && recorder.canUndo());
        overview.setEnabled(! recorder.isRecording());
        overview.select((int) recorder.sound().instrument);
        tempo.setEnabled(! recorder.isRecording() && ! recorder.isPlaying());
        tempo.setColour(juce::Slider::textBoxTextColourId, Palette::text);
        tempo.setColour(juce::Slider::textBoxBackgroundColourId, Palette::bg);
        tempo.setColour(juce::Slider::textBoxOutlineColourId, Palette::panelEdge);
        for (auto* b : buttons())
        {
            b->setColour(juce::TextButton::buttonColourId, Palette::control);
            b->setColour(juce::TextButton::textColourOffId, Palette::text);
        }
        if (recorder.isRecording())
            record.setColour(juce::TextButton::buttonColourId, Palette::recording.withAlpha(0.35f));
        if (clickOn)
            click.setColour(juce::TextButton::buttonColourId, Palette::accentOn);
        resized();   // ("Continue recording" comes and goes)
        repaint();
    }

    void resized() override
    {
        if (behind.isValid() && (getWidth() != behindW || getHeight() != behindH))
            setBehind({});   // (the window changed its size: the picture no longer fits)
        const auto b = box();
        close.setBounds(b.getRight() - 36, b.getY() + 10, 26, 22);
        overview.setBounds(b.getRight() - listW() - 8, b.getY() + 42, listW(), b.getHeight() - 50);
        const int y = trackArea().getBottom() + 12;   // right under the track
        int x = b.getX() + 12;
        for (auto* button : { &record, &more, &play, &click })
            if (button != &more || (! recorder.isRecording() && recorder.hasTake()))
            {
                button->setBounds(x, y, 44, 28);
                x += 52;
            }
        tempo.setBounds(x + 8, y, 148, 28);
        x += 8 + 148 + 16;
        for (auto* button : { &cut, &remove, &undo })
        {
            button->setBounds(x, y, 44, 28);
            x += 52;
        }
        save.setBounds(trackArea().getRight() - 44, y, 44, 28);
    }

    void paint(juce::Graphics& g) override
    {
        if (behind.isValid())
            g.drawImage(behind, getLocalBounds().toFloat());
        g.fillAll(juce::Colours::black.withAlpha(0.45f));
        const auto b = box().toFloat();
        g.setColour(Palette::rowWhite);
        g.fillRoundedRectangle(b, 10.0f);
        g.setColour(Palette::panelEdge);
        g.drawRoundedRectangle(b, 10.0f, 1.0f);
        g.setColour(Palette::text);
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(14.0f), juce::Font::bold)));
        g.drawText(recorder.isEditing() ? "Edit melody" : "Record a melody", box().getX() + 12, box().getY() + 12, 150, 18,
                   juce::Justification::left);
        g.setColour(Palette::dim);
        g.setFont(Palette::fs(11.0f));
        g.drawFittedText(recorder.keepsPlugin() ? "Plugin sound: heard here as Synth, kept when saved"
                                                : "Drag a clip to move it. S cuts at the position bar, Del removes a clip.",
                         box().getX() + 168, box().getY() + 12, juce::jmax(10, trackArea().getRight() - box().getX() - 168), 18,
                         juce::Justification::centredLeft, 1);

        const auto track = trackArea();
        g.setColour(Palette::bg);
        g.fillRoundedRectangle(track.toFloat(), 6.0f);
        const auto notes = recorder.take();
        const Song shape = barShape();
        const double bar = shape.barBeats(), position = recorder.position();
        // at least four bars; a longer take gets four more at a time
        double end = bar;
        for (const auto& n : notes)
            end = juce::jmax(end, n.start + n.length);
        if (recorder.isRecording())
            end = juce::jmax(end, position);
        if (! recorder.clips().empty())
            end = juce::jmax(end, recorder.length());
        const double shown = movingClip ? dragShown : juce::jmax(1.0, std::ceil(end / (bar * 4.0))) * bar * 4.0;
        const auto xAt = [&](double beat) { return (float) track.getX() + (float) (beat / shown) * (float) track.getWidth(); };
        // the ruler: bar numbers, and below them the beats within each bar
        const int beatsInBar = juce::jmax(1, (int) std::lround(bar));
        const bool roomForBeats = (float) track.getWidth() / (float) shown >= 12.0f;
        for (int k = 0; (double) k < shown - 0.5; ++k)
        {
            const int x = (int) xAt(k) + 3;
            if (k % beatsInBar == 0)
            {
                g.setColour(Palette::text);
                g.setFont(juce::Font(juce::FontOptions(Palette::fs(11.5f), juce::Font::bold)));
                g.drawText(juce::String(k / beatsInBar + 1), x, track.getY() - rulerH, 40, 16, juce::Justification::centredLeft);
            }
            if (roomForBeats)
            {
                g.setColour(Palette::dim);
                g.setFont(Palette::fs(10.0f));
                g.drawText(juce::String(k % beatsInBar + 1), x, track.getY() - 15, 24, 14, juce::Justification::centredLeft);
            }
        }
        for (int k = 1; (double) k < shown - 0.5; ++k)
        {
            const bool barLine = std::abs(std::fmod((double) k, bar)) < 0.01;
            g.setColour(Palette::panelEdge.withAlpha(barLine ? 0.8f : 0.25f));
            g.fillRect(xAt(k), (float) track.getY(), 1.0f, (float) track.getHeight());
        }
        // clips and notes as on the tracks
        const auto tc = Palette::trackColour(effectiveColour(recorder.sound()));
        const auto& clips = recorder.clips();
        for (int i = 0; i < (int) clips.size(); ++i)
        {
            const auto& c = clips[(size_t) i];
            const bool chosen = i == selected;
            const juce::Rectangle<float> r(xAt(c.start), (float) track.getY() + 2.0f,
                                           juce::jmax(3.0f, xAt(c.start + c.length) - xAt(c.start) - 1.0f), (float) track.getHeight() - 4.0f);
            g.setColour(tc.withAlpha(chosen ? 0.42f : 0.12f));
            g.fillRoundedRectangle(r, 4.0f);
            g.setColour(chosen ? Palette::text : tc.withAlpha(0.85f));
            g.drawRoundedRectangle(chosen ? r.reduced(1.25f) : r, 4.0f, chosen ? 2.0f : 1.0f);
            const auto title = r.withHeight(13.0f);
            juce::Path strip;
            strip.addRoundedRectangle(title.getX(), title.getY(), title.getWidth(), title.getHeight(), 4.0f, 4.0f, true, true, false, false);
            g.setColour(tc.withAlpha(0.45f));
            g.fillPath(strip);
            g.setColour(Palette::text.withAlpha(0.95f));
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(10.5f), juce::Font::bold)));
            if (title.getWidth() > 25.0f)
                g.drawText(c.name.empty() ? "Clip " + juce::String(i + 1) : juce::String(c.name), (int) title.getX() + 5, (int) title.getY(),
                           (int) title.getWidth() - 8, 13, juce::Justification::centredLeft);
        }
        // whole octaves, at least three, so that a note a bit higher or lower does not change the picture
        int lo = 127, hi = 0;
        for (const auto& n : notes)
        {
            lo = juce::jmin(lo, n.pitch);
            hi = juce::jmax(hi, n.pitch);
        }
        if (hi < lo)
        {
            lo = 48;
            hi = 83;
        }
        lo = lo / 12 * 12;
        hi = hi / 12 * 12 + 11;
        for (bool down = true; hi - lo + 1 < 36; down = ! down)
        {
            if (down && lo >= 12) lo -= 12;
            else if (hi <= 115) hi += 12;
            else lo -= 12;
        }
        const float top = (float) track.getY() + 19.0f, height = (float) track.getHeight() - 38.0f;
        for (const auto& n : notes)
        {
            const float thick = 3.0f + 3.0f * n.velocity;   // louder = chunkier
            const float y = top + height * (1.0f - (float) (n.pitch - lo) / (float) (hi - lo + 1));
            const float w = juce::jmax(3.0f, xAt(n.start + n.length) - xAt(n.start));
            auto colour = Palette::pitchColour(n.pitch).withAlpha(n.muted ? 0.4f : 0.9f);
            if (recorder.isPlaying() && ! n.muted && position >= n.start && position < n.start + n.length)
                colour = colour.interpolatedWith(colour.interpolatedWith(Palette::soundingNote, 0.55f), 1.0f);
            g.setColour(colour);
            g.fillRoundedRectangle(xAt(n.start), y - thick * 0.5f + 2.0f, w, thick, juce::jmin(thick, w) * 0.5f);
        }
        // the names of the notes that are there, left of the track; where two would overlap, one moves a column further out, and a third is left out
        std::set<int> used;
        for (const auto& n : notes)
            used.insert(n.pitch);
        g.setFont(Palette::fs(10.5f));
        float taken[2] = { 1.0e6f, 1.0e6f };   // the lowest free edge of each column, going up
        for (const int p : used)
        {
            const float y = top + height * (1.0f - (float) (p - lo) / (float) (hi - lo + 1)) + 2.0f;
            const int column = y + 6.0f <= taken[0] ? 0 : y + 6.0f <= taken[1] ? 1 : -1;
            if (column < 0)
                continue;
            taken[column] = y - 6.0f;
            g.setColour(Palette::pitchColour(p));
            g.drawText(juce::MidiMessage::getMidiNoteName(p, true, true, 3), track.getX() - 6 - (column + 1) * namesW / 2, (int) y - 7,
                       namesW / 2, 14, juce::Justification::centredRight);
        }
        if (recorder.isRecording() ? position >= recorder.recordingFrom() : ! clips.empty())
        {
            const double at = recorder.isRecording() || recorder.isPlaying() ? juce::jlimit(0.0, shown, position) : cursor;
            const float x = xAt(at);
            g.setColour(Palette::playhead);
            g.fillRect(x - 1.0f, (float) track.getY(), 2.0f, (float) track.getHeight());
            juce::Path handle;
            handle.addTriangle(x - 5.0f, (float) track.getY() - 6.0f, x + 5.0f, (float) track.getY() - 6.0f, x, (float) track.getY() + 1.0f);
            g.fillPath(handle);
        }
        if (recorder.isRecording() && position < recorder.recordingFrom())   // the count-in
        {
            g.setColour(Palette::text);
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(44.0f), juce::Font::bold)));
            g.drawText(juce::String((int) std::ceil(recorder.recordingFrom() - position - 0.02)), track, juce::Justification::centred);
        }
        else if (notes.empty() && ! recorder.isRecording())
        {
            g.setColour(Palette::dim);
            g.setFont(Palette::fs(12.5f));
            g.drawText("Just play: the first note starts recording (R starts with a count-in)", track, juce::Justification::centred);
        }
    }

    void setBars(int num, int den) { timeNum = num; timeDen = den; }
    void setBehind(juce::Image picture)   // empty: see-through again
    {
        behind = std::move(picture);
        behindW = getParentWidth();
        behindH = getParentHeight();
        setOpaque(behind.isValid());
    }

private:
    juce::Rectangle<int> box() const
    {
        return getLocalBounds().withSizeKeepingCentre(juce::jmin(1700, getWidth() - 40), juce::jmin(600, getHeight() - 40));
    }
    // The instruments, at the right; narrower in a small window, so that the buttons under the track keep their room.
    int listW() const { return juce::jmin(520, box().getWidth() * 2 / 5, juce::jmax(130, box().getWidth() - 620)); }
    juce::Rectangle<int> trackArea() const
    {
        const auto r = box().reduced(12, 0).withTrimmedTop(42 + rulerH).withTrimmedBottom(52).withTrimmedRight(listW() + 4)
                           .withTrimmedLeft(namesW);
        return r.withHeight(juce::jmin(r.getHeight(), maxTrackH));
    }
    static constexpr int rulerH = 32, maxTrackH = 260, namesW = 56;   // (namesW: the note names, left of the track)
    double shownBeats() const
    {
        if (movingClip)
            return dragShown;
        const double bar = barShape().barBeats();
        return juce::jmax(1.0, std::ceil(recorder.length() / (bar * 4.0) - 1.0e-9)) * bar * 4.0;
    }
    double beatAt(int x) const
    {
        const auto track = trackArea();
        return (double) (x - track.getX()) / (double) juce::jmax(1, track.getWidth()) * shownBeats();
    }
    void moveBar(int x)   // to a quarter beat
    {
        setBar(beatAt(x));
        recorder.seek(cursor);
    }
    Song barShape() const
    {
        Song s;
        s.timeSigNum = timeNum;
        s.timeSigDen = timeDen;
        return s;
    }
    std::vector<juce::TextButton*> buttons() { return { &record, &more, &play, &click, &cut, &remove, &undo, &save, &close }; }
    void timerCallback() override
    {
        recorder.collect();
        if (recorder.takeNoteStart())
            refresh();   // (the buttons show that it records)
        if (recorder.playedToEnd())
        {
            recorder.stop();
            cursor = 0.0;
            refresh();
        }
        if (recorder.isRecording() || recorder.isPlaying())
            repaint(trackArea());
    }

    MelodyRecorder& recorder;
    RecorderButton record, more, play, click, save, cut, remove, undo;
    juce::TextButton close;
    juce::Slider tempo;
    InstrumentOverview overview;
    bool clickOn = false, dragging = false;
    double cursor = 0.0;
    int selected = -1;
    int timeNum = 4, timeDen = 4;
    int grabbed = -1;   // the clip the mouse is on, and whether it is being moved
    bool movingClip = false;
    double grabOffset = 0.0, dragShown = 0.0;
    juce::Image behind;
    int behindW = 0, behindH = 0;
};
