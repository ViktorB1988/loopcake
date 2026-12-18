#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Song.h"
#include "Palette.h"

// Small popup with the arpeggiator settings of one track.
class ArpPanel : public juce::Component
{
public:
    std::function<void(const Arp&)> onChange;

    explicit ArpPanel(const Arp& a) : arp(a)
    {
        setSize(286, 76);

        onToggle.setButtonText("On");
        onToggle.setToggleState(arp.on, juce::dontSendNotification);
        onToggle.onClick = [this] { arp.on = onToggle.getToggleState(); changed(); };
        onToggle.setTooltip("Arpeggiator on / off");
        addAndMakeVisible(onToggle);

        pattern.setTextWhenNothingSelected("");
        for (int i = 0; i < arpNumPatterns; ++i)
            pattern.addItem(arpPatternName(i), i + 1);
        pattern.setSelectedId(arp.pattern + 1, juce::dontSendNotification);
        patternLabel.setText("Pattern", juce::dontSendNotification);
        addAndMakeVisible(patternLabel);
        pattern.setTooltip("Pattern");
        pattern.onChange = [this] { arp.pattern = pattern.getSelectedId() - 1; changed(); };
        addAndMakeVisible(pattern);
        static const int order[arpNumRates] = { 4, 9, 0, 5, 8, 1, 6, 10, 2, 7, 3 };   // slow to fast
        for (int i : order)
            rate.addItem(arpRateName(i), i + 1);
        rate.setSelectedId(arp.rate + 1, juce::dontSendNotification);
        rateLabel.setText("Rate", juce::dontSendNotification);
        addAndMakeVisible(rateLabel);
        rate.setTooltip("Rate (step length)");
        rate.onChange = [this] { arp.rate = rate.getSelectedId() - 1; changed(); };
        addAndMakeVisible(rate);
        setup(octaves, octavesLabel, "Octaves", { "1 oct", "2 oct", "3 oct" }, arp.octaves - 1, [this](int v) { arp.octaves = v + 1; });

        gateLabel.setText("Gate", juce::dontSendNotification);
        addAndMakeVisible(gateLabel);
        gate.setSliderStyle(juce::Slider::LinearHorizontal);
        gate.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 20);
        gate.setRange(0.1, 1.0, 0.01);
        gate.setValue(arp.gate, juce::dontSendNotification);
        gate.setTooltip("How long each note sounds within its step");
        gate.onValueChange = [this] { arp.gate = (float) gate.getValue(); changed(); };
        addAndMakeVisible(gate);

        // the app's own colours instead of the default grey-blue
        onToggle.setColour(juce::ToggleButton::textColourId, Palette::text);
        onToggle.setColour(juce::ToggleButton::tickColourId, Palette::accent);
        onToggle.setColour(juce::ToggleButton::tickDisabledColourId, Palette::dim);
        for (auto* l : { &patternLabel, &rateLabel, &octavesLabel, &gateLabel })
            l->setColour(juce::Label::textColourId, Palette::dim);
        for (auto* b : { &pattern, &rate, &octaves })
        {
            b->setColour(juce::ComboBox::backgroundColourId, Palette::control);
            b->setColour(juce::ComboBox::textColourId, Palette::text);
            b->setColour(juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
            b->setColour(juce::ComboBox::arrowColourId, Palette::accent);
        }
        gate.setColour(juce::Slider::trackColourId, Palette::accent);
        gate.setColour(juce::Slider::thumbColourId, Palette::accent);
        gate.setColour(juce::Slider::backgroundColourId, Palette::control);
        gate.setColour(juce::Slider::textBoxTextColourId, Palette::text);
        gate.setColour(juce::Slider::textBoxBackgroundColourId, Palette::control);
        gate.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }

    // Without the On switch (when the owner has its own one, like the clip sound panel).
    void hideOnSwitch() { showOn = false; onToggle.setVisible(false); resized(); }

    void paint(juce::Graphics& g) override { g.fillAll(Palette::bg); }

    void resized() override
    {
        // Two compact rows: [On] [Pattern] [Rate]  /  [Octaves] [Gate ----- value]   (the labels are tooltips)
        auto r = getLocalBounds().reduced(8, 8);
        auto row1 = r.removeFromTop(26);
        r.removeFromTop(6);
        auto row2 = r.removeFromTop(26);
        if (showOn)
        {
            onToggle.setBounds(row1.removeFromLeft(54));
            row1.removeFromLeft(4);
        }
        pattern.setBounds(row1.removeFromLeft(112));
        row1.removeFromLeft(6);
        rate.setBounds(row1);
        octaves.setBounds(row2.removeFromLeft(76));
        row2.removeFromLeft(6);
        gateLabel.setBounds(row2.removeFromLeft(32));
        gate.setBounds(row2);
        for (auto* l : { &patternLabel, &rateLabel, &octavesLabel })
            l->setVisible(false);
    }

private:
    Arp arp;
    bool showOn = true;
    juce::ToggleButton onToggle;
    juce::ComboBox pattern, rate, octaves;
    juce::Label patternLabel, rateLabel, octavesLabel, gateLabel;
    juce::Slider gate;

    void changed() { if (onChange) onChange(arp); }

    void setup(juce::ComboBox& box, juce::Label& label, const juce::String& name, const juce::StringArray& items, int selected,
               std::function<void(int)> set)
    {
        label.setText(name, juce::dontSendNotification);
        addAndMakeVisible(label);
        box.addItemList(items, 1);
        box.setSelectedItemIndex(selected, juce::dontSendNotification);
        box.setTooltip(name);
        box.onChange = [this, &box, set] { set(box.getSelectedItemIndex()); changed(); };
        addAndMakeVisible(box);
    }
};
