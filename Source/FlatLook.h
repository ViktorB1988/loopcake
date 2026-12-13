#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Palette.h"

// Flat, borderless look for the transport bar: icon buttons (component id "play" / "rec"),
// plain buttons for the rest, and the tempo slider drawn as a big "130 BPM" number.
class FlatLook : public juce::LookAndFeel_V4
{
public:
    juce::Font getMenuBarFont(juce::MenuBarComponent&, int, const juce::String&) override
    {
        return juce::Font(juce::FontOptions(14.0f));
    }

    void drawMenuBarBackground(juce::Graphics& g, int, int, bool, juce::MenuBarComponent&) override { g.fillAll(Palette::topBar); }

    juce::Font getPopupMenuFont() override { return juce::Font(juce::FontOptions(14.5f)); }   // menu text

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hover, bool down) override
    {
        if (b.getComponentID() == "play")
        {
            // Idle: soft plum with a faint top light. Playing: light icing pink. Both with rounded corners.
            const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
            const float lift = down ? 0.12f : hover ? 0.06f : 0.0f;
            juce::Colour top, bottom;
            if (b.getToggleState())
            {
                top = Palette::accent.interpolatedWith(juce::Colours::white, 0.68f);
                bottom = Palette::accent.interpolatedWith(juce::Colours::white, 0.36f);
            }
            else
            {
                const auto base = b.findColour(juce::TextButton::buttonColourId);
                top = base.brighter(0.18f);
                bottom = base.darker(0.12f);
            }
            g.setGradientFill(juce::ColourGradient(top.brighter(lift), 0.0f, r.getY(), bottom.brighter(lift), 0.0f, r.getBottom(), false));
            g.fillRoundedRectangle(r, 10.0f);
            g.setColour(juce::Colours::white.withAlpha(b.getToggleState() ? 0.35f : 0.12f));
            g.drawLine(r.getX() + 10.0f, r.getY() + 1.0f, r.getRight() - 10.0f, r.getY() + 1.0f, 1.0f);   // top light
            return;
        }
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
            const auto c = area.getCentre();
            const auto icing = Palette::accent.interpolatedWith(juce::Colours::white, 0.38f);
            if (b.getToggleState())
            {
                g.setColour(Palette::accent.darker(0.75f));   // stop: a rounded dark berry square on the light icing
                g.fillRoundedRectangle(area.withSizeKeepingCentre(13.0f, 13.0f), 3.5f);
            }
            else
            {
                juce::Path tri;   // play: a triangle with softly rounded corners
                tri.addTriangle(c.x - 5.0f, c.y - 7.5f, c.x - 5.0f, c.y + 7.5f, c.x + 8.0f, c.y);
                g.setColour(Palette::lightTheme ? Palette::accent : juce::Colours::white);
                g.fillPath(tri.createPathWithRoundedCorners(3.0f));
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

    // ---- Dialogs (AlertWindow): same dark purple as the app, small icon badge, rounded buttons.
    void drawAlertBox(juce::Graphics& g, juce::AlertWindow& a, const juce::Rectangle<int>& textArea, juce::TextLayout& layout) override
    {
        const auto bounds = a.getLocalBounds().toFloat();
        g.setColour(Palette::bg);
        g.fillRect(bounds);
        g.setColour(Palette::control);
        g.drawRect(bounds, 1.0f);

        const auto type = a.getAlertType();
        if (type != juce::MessageBoxIconType::NoIcon)
        {
            const juce::String glyph = type == juce::MessageBoxIconType::WarningIcon ? "!" : type == juce::MessageBoxIconType::InfoIcon ? "i" : "?";
            const auto badge = juce::Rectangle<float>(32.0f, 32.0f).withPosition((float) textArea.getX() - 52.0f, (float) textArea.getY() + 2.0f);
            g.setColour(Palette::accent.withAlpha(0.18f));
            g.fillEllipse(badge);
            g.setColour(Palette::accent);
            g.setFont(juce::Font(juce::FontOptions(19.0f, juce::Font::bold)));
            g.drawText(glyph, badge.toNearestInt(), juce::Justification::centred);
        }

        g.setColour(Palette::text);
        layout.draw(g, textArea.toFloat());
    }

    juce::Font getAlertWindowTitleFont() override   { return juce::Font(juce::FontOptions(16.0f, juce::Font::bold)); }
    juce::Font getAlertWindowMessageFont() override { return juce::Font(juce::FontOptions(14.0f)); }
    juce::Font getAlertWindowFont() override        { return juce::Font(juce::FontOptions(14.0f)); }
    int getAlertWindowButtonHeight() override       { return 30; }

    juce::Font getTextButtonFont(juce::TextButton&, int) override { return juce::Font(juce::FontOptions(13.5f)); }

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
        g.setColour(Palette::text.withAlpha(alpha));
        g.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
        g.drawText(juce::String((int) s.getValue()), r.removeFromLeft(r.getWidth() - 40), juce::Justification::centredRight);
        g.setColour(Palette::dim.withAlpha(alpha));
        g.setFont(11.0f);
        g.drawText("BPM", r.withTrimmedLeft(4), juce::Justification::centredLeft);
    }
};
