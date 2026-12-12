#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Flat, borderless look for the transport bar: icon buttons (component id "play" / "rec"),
// plain buttons for the rest, and the tempo slider drawn as a big "130 BPM" number.
class FlatLook : public juce::LookAndFeel_V4
{
public:
    juce::Font getMenuBarFont(juce::MenuBarComponent&, int, const juce::String&) override
    {
        return juce::Font(juce::FontOptions(14.0f));
    }

    juce::Font getPopupMenuFont() override { return juce::Font(juce::FontOptions(14.5f)); }   // menu text

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hover, bool down) override
    {
        auto c = b.findColour(b.getToggleState() ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId);
        if (!b.isEnabled())   c = c.withAlpha(0.5f);
        else if (down)        c = c.brighter(0.25f);
        else if (hover)       c = c.brighter(0.12f);
        g.setColour(c);
        g.fillRoundedRectangle(b.getLocalBounds().toFloat(), 6.0f);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        const auto area = b.getLocalBounds().toFloat();
        const auto id = b.getComponentID();
        const auto col = b.findColour(b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                             .withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.5f);

        if (id == "play")
        {
            const auto icon = area.withSizeKeepingCentre(14.0f, 14.0f);
            g.setColour(col);
            if (b.getToggleState())
                g.fillRect(icon);                                              // stop square
            else
            {
                juce::Path p;
                p.addTriangle(icon.getX() + 1, icon.getY(), icon.getX() + 1, icon.getBottom(), icon.getRight(), icon.getCentreY());
                g.fillPath(p);                                                 // play triangle
            }
        }
        else if (id == "rec")
        {
            const auto c = area.getCentre();
            if (b.getToggleState())
            {
                // Oven light: a soft red glow around the lit button while recording.
                juce::ColourGradient glow(juce::Colour(0x99ff6b6b), c.x, c.y, juce::Colour(0x00ff6b6b), c.x + 24.0f, c.y, true);
                g.setGradientFill(glow);
                g.fillEllipse(area.withSizeKeepingCentre(48.0f, 48.0f));
            }
            g.setColour(b.getToggleState() ? juce::Colours::white : juce::Colour(0xffe05050));
            g.fillEllipse(area.withSizeKeepingCentre(14.0f, 14.0f));
            g.setColour(juce::Colour(0xffe05050).withAlpha(b.getToggleState() ? 0.0f : 0.8f));
            g.drawEllipse(area.withSizeKeepingCentre(22.0f, 22.0f), 1.5f);   // timer-dial ring
        }
        else
        {
            g.setColour(col);
            g.setFont(13.5f);
            g.drawText(b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
        }
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                          juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (s.getComponentID() != "tempo")
        {
            juce::LookAndFeel_V4::drawLinearSlider(g, x, y, w, h, pos, minPos, maxPos, style, s);
            return;
        }

        if (s.isMouseOverOrDragging() && s.isEnabled())
        {
            g.setColour(juce::Colours::white.withAlpha(0.06f));
            g.fillRoundedRectangle(s.getLocalBounds().toFloat(), 6.0f);
        }
        const auto alpha = s.isEnabled() ? 1.0f : 0.5f;
        auto r = s.getLocalBounds();
        g.setColour(juce::Colour(0xfffbeef8).withAlpha(alpha));
        g.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
        g.drawText(juce::String((int) s.getValue()), r.removeFromLeft(r.getWidth() - 40), juce::Justification::centredRight);
        g.setColour(juce::Colour(0xffb9a3c4).withAlpha(alpha));
        g.setFont(11.0f);
        g.drawText("BPM", r.withTrimmedLeft(4), juce::Justification::centredLeft);
    }
};
