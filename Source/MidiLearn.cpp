#include "MidiLearn.h"
#include "Palette.h"

MidiLearnComponent::MidiLearnComponent()
{
    const juce::Colour &text = Palette::text, &dim = Palette::dim, &button = Palette::control;

    hint.setText("Click Learn, then move a knob / press a button on your controller. Mappings are remembered per device.",
                 juce::dontSendNotification);
    hint.setColour(juce::Label::textColourId, dim);
    hint.setFont(juce::FontOptions(Palette::fs(13.0f)));
    addAndMakeVisible(hint);

    for (int a = 0; a < MidiLearn::numActions; ++a)
    {
        auto* r = rows.add(new Row());
        r->name.setText(MidiLearn::actionName(a), juce::dontSendNotification);
        r->name.setColour(juce::Label::textColourId, text);
        r->binding.setColour(juce::Label::textColourId, dim);
        for (auto* b : { &r->learn, &r->clear })
        {
            b->setColour(juce::TextButton::buttonColourId, button);
            b->setColour(juce::TextButton::textColourOffId, text);
            b->setWantsKeyboardFocus(false);
            addAndMakeVisible(b);
        }
        r->learn.onClick = [this, a] { if (onLearn) onLearn(a); };
        r->clear.onClick = [this, a] { if (onClear) onClear(a); };
        addAndMakeVisible(r->name);
        addAndMakeVisible(r->binding);
    }

    last.setColour(juce::Label::textColourId, dim);
    last.setFont(juce::FontOptions(Palette::fs(12.5f)));
    addAndMakeVisible(last);
    setSize(640, 100 + 34 * MidiLearn::numActions);
}

void MidiLearnComponent::update(const MidiBinding* bindings, int learning, const juce::String& lastMessage)
{
    for (int a = 0; a < MidiLearn::numActions; ++a)
    {
        rows[a]->binding.setText(a == learning ? "move a control..." : MidiLearn::describe(bindings[a]), juce::dontSendNotification);
        rows[a]->learn.setButtonText(a == learning ? "Cancel" : "Learn");
        rows[a]->clear.setEnabled(bindings[a].valid);
    }
    last.setText("Last message received: " + (lastMessage.isEmpty() ? juce::String("none yet") : lastMessage), juce::dontSendNotification);
}

void MidiLearnComponent::resized()
{
    auto r = getLocalBounds().reduced(16, 12);
    hint.setBounds(r.removeFromTop(26));
    r.removeFromTop(6);
    for (auto* row : rows)
    {
        auto line = r.removeFromTop(34);
        row->clear.setBounds(line.removeFromRight(60).reduced(0, 3));
        line.removeFromRight(6);
        row->learn.setBounds(line.removeFromRight(70).reduced(0, 3));
        line.removeFromRight(10);
        row->binding.setBounds(line.removeFromRight(170));
        row->name.setBounds(line);
    }
    r.removeFromTop(6);
    last.setBounds(r.removeFromTop(24));
}
