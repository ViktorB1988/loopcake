#pragma once

#include <algorithm>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "CategoryBlocks.h"
#include "InstrumentPicker.h"
#include "MelodyRecorder.h"
#include "Palette.h"

// A button with a picture in place of words; the words are its tooltip.
struct RecorderButton : juce::TextButton
{
    enum class Icon { record, more, play, stop, click, save };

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

    void opened()
    {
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
                   recorder.isRecording() ? "Stop (Space)" : recorder.hasTake() ? "Record again" : "Record (Space)");
        more.setVisible(! recorder.isRecording() && recorder.hasTake());
        play.set(recorder.isPlaying() ? RecorderButton::Icon::stop : RecorderButton::Icon::play, recorder.isPlaying() ? "Stop" : "Play");
        click.set(RecorderButton::Icon::click, clickOn ? "Click is on" : "Click is off");
        play.setEnabled(! recorder.isRecording() && recorder.hasTake());
        save.setEnabled(! recorder.isRecording() && recorder.hasTake());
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
        const auto b = box();
        close.setBounds(b.getRight() - 36, b.getY() + 10, 26, 22);
        overview.setBounds(b.getRight() - listW() - 8, b.getY() + 42, listW(), b.getHeight() - 50);
        const int y = b.getBottom() - 40;
        int x = b.getX() + 12;
        for (auto* button : { &record, &more, &play, &click })
            if (button != &more || (! recorder.isRecording() && recorder.hasTake()))
            {
                button->setBounds(x, y, 44, 28);
                x += 52;
            }
        tempo.setBounds(x + 8, y, 148, 28);
        save.setBounds(trackArea().getRight() - 44, y, 44, 28);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colours::black.withAlpha(0.45f));
        const auto b = box().toFloat();
        g.setColour(Palette::rowWhite);
        g.fillRoundedRectangle(b, 10.0f);
        g.setColour(Palette::panelEdge);
        g.drawRoundedRectangle(b, 10.0f, 1.0f);
        g.setColour(Palette::text);
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(14.0f), juce::Font::bold)));
        g.drawText("Record a melody", box().getX() + 12, box().getY() + 12, 220, 18, juce::Justification::left);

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
        const double shown = juce::jmax(1.0, std::ceil(end / (bar * 4.0))) * bar * 4.0;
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
        int lo = 60, hi = 72;   // an octave at least; wider as the notes need
        if (! notes.empty())
        {
            lo = 127;
            hi = 0;
            for (const auto& n : notes)
            {
                lo = juce::jmin(lo, n.pitch);
                hi = juce::jmax(hi, n.pitch);
            }
        }
        const float rows = (float) juce::jmax(12, hi - lo + 3), rowH = (float) track.getHeight() / rows;
        const float base = (float) track.getBottom() - (rows - (float) (hi - lo + 1)) * 0.5f * rowH;
        g.setColour(Palette::accent);
        for (const auto& n : notes)
            g.fillRect(xAt(n.start), base - (float) (n.pitch - lo + 1) * rowH,
                       juce::jmax(3.0f, xAt(n.start + n.length) - xAt(n.start) - 1.0f), juce::jmax(3.0f, rowH - 1.0f));
        if ((recorder.isRecording() && position >= recorder.recordingFrom()) || (recorder.isPlaying() && position <= shown))
        {
            g.setColour(Palette::playhead);
            g.fillRect(xAt(juce::jmax(0.0, position)) - 1.0f, (float) track.getY(), 2.0f, (float) track.getHeight());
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
            g.drawText("Press Record (or Space) and play", track, juce::Justification::centred);
        }
    }

    void setBars(int num, int den) { timeNum = num; timeDen = den; }

private:
    juce::Rectangle<int> box() const
    {
        return getLocalBounds().withSizeKeepingCentre(juce::jmin(1700, getWidth() - 40), juce::jmin(600, getHeight() - 40));
    }
    // The instruments, at the right; narrower in a small window, so that the buttons under the track keep their room.
    int listW() const { return juce::jmin(520, box().getWidth() * 2 / 5, juce::jmax(130, box().getWidth() - 440)); }
    juce::Rectangle<int> trackArea() const
    {
        return box().reduced(12, 0).withTrimmedTop(42 + rulerH).withTrimmedBottom(52).withTrimmedRight(listW() + 4);
    }
    static constexpr int rulerH = 32;
    Song barShape() const
    {
        Song s;
        s.timeSigNum = timeNum;
        s.timeSigDen = timeDen;
        return s;
    }
    std::vector<juce::TextButton*> buttons() { return { &record, &more, &play, &click, &save, &close }; }
    void timerCallback() override
    {
        recorder.collect();
        if (recorder.playedToEnd())
        {
            recorder.stop();
            refresh();
        }
        if (recorder.isRecording() || recorder.isPlaying())
            repaint(trackArea());
    }

    MelodyRecorder& recorder;
    RecorderButton record, more, play, click, save;
    juce::TextButton close;
    juce::Slider tempo;
    InstrumentOverview overview;
    bool clickOn = false;
    int timeNum = 4, timeDen = 4;
};
