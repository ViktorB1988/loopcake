#pragma once

#include <functional>
#include <set>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Palette.h"

// The on-screen piano that goes with the virtual keyboard: shows which computer key plays which note, lights the notes that sound,
// and can also be played with the mouse.
class VirtualKeyboardBar : public juce::Component
{
public:
    static constexpr int height = 78;
    static constexpr int computerKeys = 17;   // C .. E of the next octave: the ones the computer keys "awsedftgyhujkolp;" play
    int numKeys = 25;                         // keys shown (25 .. 88); the rest can be played with the mouse

    int baseNote = 60;                    // note of the first key
    std::set<int> down;                   // notes that sound right now (kept by the owner)
    std::function<void(int)> onNoteOn, onNoteOff;

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::rollBg);
        g.setColour(Palette::gridBar.withAlpha(0.45f));
        g.fillRect(0, 0, getWidth(), 1);

        const auto area = keysArea();
        static const char letters[] = "awsedftgyhujkolp;";
        const float ww = area.getWidth() / (float) whiteCount();
        for (int pass = 0; pass < 2; ++pass)   // white keys first, black keys on top
            for (int i = 0; i < numKeys; ++i)
            {
                const bool black = isBlack(i);
                if (black != (pass == 1))
                    continue;
                auto r = keyRect(i, area, ww);
                const bool on = down.count(baseNote + i) > 0 || mouseNote == baseNote + i;
                g.setColour(on ? Palette::toolButton : black ? juce::Colour(0xff1a1226) : juce::Colour(0xffe9e2f2));
                g.fillRoundedRectangle(r.reduced(0.5f), 3.0f);
                g.setColour(black ? Palette::gridBar : juce::Colour(0xff8a7a9c));
                g.drawRoundedRectangle(r.reduced(0.5f), 3.0f, 1.0f);
                g.setColour(on ? Palette::bg : black ? juce::Colour(0xffc9bcd9) : juce::Colour(0xff5a4a6c));
                g.setFont(juce::FontOptions(12.0f));
                if (i < computerKeys)
                g.drawText(juce::String::charToString((juce::juce_wchar) juce::CharacterFunctions::toUpperCase(letters[i])),
                           r.withTrimmedBottom(black ? r.getHeight() * 0.4f : 6.0f), black ? juce::Justification::centred : juce::Justification::centredBottom);
            }

        g.setColour(Palette::toolButton);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText("Octave " + juce::String(baseNote / 12 - 1) + "   (Z / X)", getLocalBounds().removeFromRight(110).withTrimmedRight(8), juce::Justification::centredRight);
    }

    void mouseDown(const juce::MouseEvent& e) override { press(e.position); }
    void mouseDrag(const juce::MouseEvent& e) override { press(e.position); }
    void mouseUp(const juce::MouseEvent&) override { release(); }

private:
    int mouseNote = -1;

    static bool isBlack(int i) { const int n = i % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
    int whiteCount() const { int c = 0; for (int i = 0; i < numKeys; ++i) c += isBlack(i) ? 0 : 1; return c; }

    juce::Rectangle<float> keysArea() const
    {
        return getLocalBounds().toFloat().withTrimmedRight(118).reduced(8.0f, 6.0f).withTrimmedTop(1.0f);
    }

    juce::Rectangle<float> keyRect(int i, juce::Rectangle<float> area, float ww) const
    {
        int whites = 0;
        for (int k = 0; k < i; ++k)
            whites += isBlack(k) ? 0 : 1;
        if (!isBlack(i))
            return { area.getX() + whites * ww, area.getY(), ww, area.getHeight() };
        return { area.getX() + whites * ww - ww * 0.3f, area.getY(), ww * 0.6f, area.getHeight() * 0.6f };
    }

    int noteAt(juce::Point<float> p) const
    {
        const auto area = keysArea();
        const float ww = area.getWidth() / (float) whiteCount();
        for (int pass = 0; pass < 2; ++pass)   // black keys are on top
            for (int i = 0; i < numKeys; ++i)
                if (isBlack(i) == (pass == 0) && keyRect(i, area, ww).contains(p))
                    return baseNote + i;
        return -1;
    }

    void press(juce::Point<float> p)
    {
        const int n = noteAt(p);
        if (n == mouseNote)
            return;
        release();
        mouseNote = n;
        if (n >= 0 && onNoteOn)
            onNoteOn(n);
        repaint();
    }

    void release()
    {
        if (mouseNote >= 0 && onNoteOff)
            onNoteOff(mouseNote);
        mouseNote = -1;
        repaint();
    }
};
