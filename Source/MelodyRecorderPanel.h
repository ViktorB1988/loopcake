#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "MelodyRecorder.h"
#include "Palette.h"

// The popup of the melody recorder: a small track view of one track. It covers the window, so that the project
// cannot be touched by mouse while it is open; the box in the middle is what is seen.
class MelodyRecorderPanel : public juce::Component, private juce::Timer
{
public:
    std::function<void()> onClose, onSave, onRecord, onContinue, onPlay;   // record / continue / play also stop
    std::function<void()> onInstrument;                        // choose another sound
    juce::Component& instrumentButton() { return instrument; }

    explicit MelodyRecorderPanel(MelodyRecorder& r) : recorder(r)
    {
        record.onClick = [this] { if (onRecord) onRecord(); };
        more.onClick = [this] { if (onContinue) onContinue(); };
        play.onClick = [this] { if (onPlay) onPlay(); };
        save.onClick = [this] { if (onSave) onSave(); };
        instrument.onClick = [this] { if (onInstrument) onInstrument(); };
        click.onClick = [this] { clickOn = ! clickOn; recorder.setMetronome(clickOn); refresh(); };
        close.setButtonText(juce::String::charToString(0x00d7));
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
        recorder.setMetronome(clickOn);
        refresh();
        startTimerHz(30);
    }
    void closed() { stopTimer(); }

    void refresh()
    {
        record.setButtonText(recorder.isRecording() ? "Stop" : recorder.hasTake() ? "Record again" : "Record");
        more.setVisible(! recorder.isRecording() && recorder.hasTake());
        play.setButtonText(recorder.isPlaying() ? "Stop" : "Play");
        click.setButtonText(clickOn ? "Click on" : "Click off");
        play.setEnabled(! recorder.isRecording() && recorder.hasTake());
        save.setEnabled(! recorder.isRecording() && recorder.hasTake());
        instrument.setEnabled(! recorder.isRecording());
        instrument.setButtonText(juce::String(instrumentLabel(recorder.sound().instrument)));
        for (auto* b : buttons())
        {
            b->setColour(juce::TextButton::buttonColourId, Palette::control);
            b->setColour(juce::TextButton::textColourOffId, Palette::text);
        }
        if (recorder.isRecording())
            record.setColour(juce::TextButton::buttonColourId, Palette::recording);
        repaint();
    }

    void resized() override
    {
        const auto b = box();
        close.setBounds(b.getRight() - 36, b.getY() + 10, 26, 22);
        instrument.setBounds(b.getRight() - 236, b.getY() + 10, 190, 22);
        const int y = b.getBottom() - 40;
        record.setBounds(b.getX() + 12, y, 110, 28);
        more.setBounds(b.getX() + 128, y, 144, 28);
        play.setBounds(b.getX() + 278, y, 70, 28);
        click.setBounds(b.getX() + 354, y, 80, 28);
        save.setBounds(b.getRight() - 162, y, 150, 28);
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
        return getLocalBounds().withSizeKeepingCentre(juce::jmin(680, getWidth() - 40), juce::jmin(300, getHeight() - 40));
    }
    juce::Rectangle<int> trackArea() const { return box().reduced(12, 0).withTrimmedTop(42).withTrimmedBottom(52); }
    Song barShape() const
    {
        Song s;
        s.timeSigNum = timeNum;
        s.timeSigDen = timeDen;
        return s;
    }
    std::vector<juce::TextButton*> buttons() { return { &record, &more, &play, &click, &save, &instrument, &close }; }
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
    juce::TextButton record, more { "Continue recording" }, play, click, save { "Save to melodies" }, instrument, close;
    bool clickOn = false;
    int timeNum = 4, timeDen = 4;
};
