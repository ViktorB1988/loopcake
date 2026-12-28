#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "DrumLibrary.h"
#include "Palette.h"

// The Beat builder's own colour (instead of the theme's accent and the track's colour).
inline const juce::Colour beatBlue { 0xff2f6fd6 };

// The little editor of a custom drum, inside the Beat builder: five sliders, a name, Save.
class DrumEditor : public juce::Component
{
public:
    std::function<void(const DrumSound&)> onChange;                        // hear it
    std::function<void(const juce::String&, const DrumSound&)> onSave;
    std::function<void()> onCancel, onReset;   // (reset: only for a single hit)
    static constexpr int width = 310, height = 262, hitHeight = 230;

    DrumEditor()
    {
        static const struct { const char* name; double lo, hi; } set[5] = {
            { "Tune", -24, 12 }, { "Length", 25, 300 }, { "Brightness", 0, 100 }, { "Click", 0, 100 }, { "Level", 0, 150 } };
        for (int i = 0; i < 5; ++i)
        {
            auto& s = sliders[i];
            names[i] = set[i].name;
            s.setSliderStyle(juce::Slider::LinearBar);
            s.setRange(set[i].lo, set[i].hi, 1.0);
            s.setTextValueSuffix(i == 0 ? " semitones" : " %");
            s.setWantsKeyboardFocus(false);
            s.setMouseClickGrabsKeyboardFocus(false);
            s.onValueChange = [this] { if (onChange) onChange(sound()); };
            addAndMakeVisible(s);
        }
        name.setFont(juce::Font(juce::FontOptions(Palette::fs(13.0f))));
        name.setInputRestrictions(24);
        name.onReturnKey = [this] { done(); };
        name.onEscapeKey = [this] { if (onCancel) onCancel(); };
        addAndMakeVisible(name);
        save.setButtonText("Save drum");
        save.onClick = [this] { done(); };
        cancel.setButtonText("Cancel");
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        reset.setButtonText("Reset");
        reset.setTooltip("Sound like the drum again");
        reset.onClick = [this] { if (onReset) onReset(); };
        for (auto* b : { &save, &cancel, &reset })
        {
            b->setWantsKeyboardFocus(false);
            addAndMakeVisible(b);
        }
    }

    // One hit of the loop: the same sliders, no name.
    void showHit(const juce::String& newTitle, const DrumSound& s)
    {
        forHit = true;
        show(newTitle, {}, s, true);
    }
    bool isForHit() const { return forHit; }
    void setSound(const DrumSound& s)
    {
        base = s.base;
        const float values[5] = { s.tune, s.length * 100.0f, s.bright * 100.0f, s.click * 100.0f, s.level * 100.0f };
        for (int i = 0; i < 5; ++i)
            sliders[i].setValue(values[i], juce::dontSendNotification);
    }

    void show(const juce::String& newTitle, const juce::String& drumName, const DrumSound& s, bool hit = false)
    {
        forHit = hit;
        title = newTitle;
        setSound(s);
        name.setVisible(! hit);
        reset.setVisible(hit);
        save.setButtonText(hit ? "Done" : "Save drum");
        for (int i = 0; i < 5; ++i)
        {
            sliders[i].setColour(juce::Slider::textBoxTextColourId, Palette::text);
            sliders[i].setColour(juce::Slider::trackColourId, beatBlue);
            sliders[i].setColour(juce::Slider::textBoxBackgroundColourId, Palette::bg);
            sliders[i].setColour(juce::Slider::textBoxOutlineColourId, Palette::panelEdge);
        }
        name.setColour(juce::TextEditor::backgroundColourId, Palette::bg);
        name.setColour(juce::TextEditor::textColourId, Palette::text);
        name.setColour(juce::TextEditor::outlineColourId, Palette::panelEdge);
        name.setText(drumName, false);
        name.applyColourToAllText(Palette::text);
        for (auto* b : { &save, &cancel, &reset })
        {
            b->setColour(juce::TextButton::buttonColourId, b == &save ? beatBlue : Palette::control);
            b->setColour(juce::TextButton::textColourOffId, Palette::text);
        }
        setVisible(true);
        resized();
        repaint();
    }

    DrumSound sound() const
    {
        DrumSound s;
        s.base = base;
        s.tune = (float) sliders[0].getValue();
        s.length = (float) sliders[1].getValue() / 100.0f;
        s.bright = (float) sliders[2].getValue() / 100.0f;
        s.click = (float) sliders[3].getValue() / 100.0f;
        s.level = (float) sliders[4].getValue() / 100.0f;
        return s;
    }

    void paint(juce::Graphics& g) override
    {
        g.setColour(Palette::rowWhite);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 8.0f);
        g.setColour(beatBlue);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.75f), 8.0f, 1.5f);
        g.setColour(Palette::text);
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(13.0f), juce::Font::bold)));
        g.drawText(title, 12, 8, getWidth() - 24, 18, juce::Justification::left);
        g.setColour(Palette::dim);
        g.setFont(Palette::fs(12.0f));
        for (int i = 0; i < 5; ++i)
            g.drawText(names[i], 12, sliders[i].getY(), 76, sliders[i].getHeight(), juce::Justification::centredLeft);
        if (! forHit)
            g.drawText("Name", 12, name.getY(), 76, name.getHeight(), juce::Justification::centredLeft);
    }

    void resized() override
    {
        for (int i = 0; i < 5; ++i)
            sliders[i].setBounds(92, 34 + i * 30, getWidth() - 104, 24);
        name.setBounds(92, 188, getWidth() - 104, 26);
        save.setBounds(12, getHeight() - 36, 110, 26);
        cancel.setBounds(130, getHeight() - 36, 80, 26);
        reset.setBounds(218, getHeight() - 36, 80, 26);
    }

private:
    void done()
    {
        const auto typed = name.getText().trim();
        if (onSave)
            onSave(typed.isEmpty() ? juce::String("My drum") : typed, sound());
    }

    juce::Slider sliders[5];
    juce::String names[5], title;
    juce::TextEditor name;
    juce::TextButton save, cancel, reset;
    int base = 0;
    bool forHit = false;
};
