#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Palette.h"

// Small popup with the two sound controls of a track (cutoff + resonance for the synth, tone + decay for the other built-in sounds).
class ToneBox : public juce::Component
{
public:
    std::function<void(int which, float value)> onChange;   // which: 0 = cutoff / tone, 1 = resonance / decay

    ToneBox(bool synth, float first, float second)
    {
        setSize(240, 84);
        const char* names[2] = { synth ? "Cutoff" : "Tone", synth ? "Resonance" : "Decay" };
        const float vals[2] = { first, second };
        for (int k = 0; k < 2; ++k)
        {
            labels[k].setText(names[k], juce::dontSendNotification);
            labels[k].setColour(juce::Label::textColourId, Palette::text);
            addAndMakeVisible(labels[k]);
            sliders[k].setSliderStyle(juce::Slider::LinearHorizontal);
            sliders[k].setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            sliders[k].setRange(0.0, 1.0, 0.001);
            sliders[k].setValue(vals[k], juce::dontSendNotification);
            sliders[k].setColour(juce::Slider::trackColourId, Palette::accent);
            sliders[k].onValueChange = [this, k] { if (onChange) onChange(k, (float) sliders[k].getValue()); };
            addAndMakeVisible(sliders[k]);
        }
    }

    void paint(juce::Graphics& g) override { g.fillAll(Palette::bg); }

    void resized() override
    {
        auto r = getLocalBounds().reduced(12, 10);
        for (int k = 0; k < 2; ++k)
        {
            auto row = r.removeFromTop(30);
            labels[k].setBounds(row.removeFromLeft(78));
            sliders[k].setBounds(row);
            r.removeFromTop(4);
        }
    }

private:
    juce::Label labels[2];
    juce::Slider sliders[2];
};
