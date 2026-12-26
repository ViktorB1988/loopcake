#pragma once

#include "Palette.h"
#include "PluginHost.h"

// Settings > VST3 plugins > Enable or disable...: one tick per plugin. A disabled plugin is no longer offered when choosing
// an instrument or an effect; tracks that already use it keep playing it.
class PluginToggles : public juce::Component
{
public:
    PluginToggles(PluginHost& host, std::function<void()> onChange)
    {
        const std::pair<juce::String, std::vector<juce::PluginDescription>> groups[] = { { "Instruments", host.allOf(true) }, { "Effects", host.allOf(false) } };
        for (const auto& [title, plugins] : groups)
        {
            if (plugins.empty())
                continue;
            auto* head = labels.add(new juce::Label({}, title));
            head->setFont(juce::Font(juce::FontOptions(Palette::fs(14.0f), juce::Font::bold)));
            head->setColour(juce::Label::textColourId, Palette::accent);
            list.addAndMakeVisible(head);
            rows.push_back(head);
            for (const auto& d : plugins)
            {
                auto* t = toggles.add(new juce::ToggleButton(d.name + "  (" + d.manufacturerName + ")"));
                const auto id = PluginHost::identifierOf(d);
                t->setToggleState(!host.isDisabled(id), juce::dontSendNotification);
                t->setColour(juce::ToggleButton::textColourId, Palette::text);
                t->setColour(juce::ToggleButton::tickColourId, Palette::accent);
                t->onClick = [&host, t, id, onChange]
                {
                    host.setDisabled(id, !t->getToggleState());
                    if (onChange) onChange();
                };
                list.addAndMakeVisible(t);
                rows.push_back(t);
            }
        }
        if (rows.empty())
        {
            auto* none = labels.add(new juce::Label({}, "No VST3 plugins found yet."));
            none->setColour(juce::Label::textColourId, Palette::dim);
            list.addAndMakeVisible(none);
            rows.push_back(none);
        }
        view.setViewedComponent(&list, false);
        view.setScrollBarsShown(true, false);
        addAndMakeVisible(view);
        setSize(420, juce::jlimit(120, 480, (int) rows.size() * rowH + 16));
    }

    void resized() override
    {
        view.setBounds(getLocalBounds().reduced(8));
        const int w = view.getWidth() - view.getScrollBarThickness();
        list.setSize(w, (int) rows.size() * rowH);
        for (int i = 0; i < (int) rows.size(); ++i)
            rows[(size_t) i]->setBounds(0, i * rowH, w, rowH);
    }

private:
    static constexpr int rowH = 26;
    juce::Viewport view;
    juce::Component list;
    juce::OwnedArray<juce::Label> labels;
    juce::OwnedArray<juce::ToggleButton> toggles;
    std::vector<juce::Component*> rows;
};
