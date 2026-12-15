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
        return juce::Font(juce::FontOptions(Palette::fs(14.0f)));
    }

    void drawMenuBarBackground(juce::Graphics& g, int, int, bool, juce::MenuBarComponent&) override { g.fillAll(Palette::topBar); }

    juce::Font getPopupMenuFont() override { return juce::Font(juce::FontOptions(Palette::fs(14.5f))); }   // menu text

    // Popups (ARP, envelope, tone...): app background with a fine plum frame instead of the default grey-blue.
    void drawCallOutBoxBackground(juce::CallOutBox&, juce::Graphics& g, const juce::Path& path, juce::Image&) override
    {
        g.setColour(Palette::bg);
        g.fillPath(path);
        g.setColour(Palette::control.brighter(0.3f));
        g.strokePath(path, juce::PathStrokeType(1.2f));
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hover, bool down) override
    {
        if (b.getComponentID() == "play" || b.getComponentID() == "rec")
        {
            // Idle: soft plum with a faint top light. Playing: light icing pink. Both with rounded corners.
            const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
            const float lift = down ? 0.12f : hover ? 0.06f : 0.0f;
            // Filled in the play colour (blueberry glaze) with a dark icon, like a switched-on button; a little brighter while playing.
            // (the record button is the same, turning red while it records)
            const bool isRec = b.getComponentID() == "rec", on = b.getToggleState();
            const auto base = Palette::toolButton;   // the pink of the switched-on tool buttons ("Show other clips")
            juce::Colour top, bottom;
            if (isRec && !on)   // plum button
                top = bottom = Palette::control;
            else if (on) { top = base.interpolatedWith(juce::Colours::white, 0.4f); bottom = base; }   // playing: lighter
            else         { top = bottom = base; }                                                        // idle: flat pink
            g.setGradientFill(juce::ColourGradient(top.brighter(lift), 0.0f, r.getY(), bottom.brighter(lift), 0.0f, r.getBottom(), false));
            g.fillRoundedRectangle(r, 10.0f);
            g.setColour(juce::Colours::white.withAlpha(isRec && !on ? 0.0f : 0.12f));
            g.drawLine(r.getX() + 10.0f, r.getY() + 1.0f, r.getRight() - 10.0f, r.getY() + 1.0f, 1.0f);   // top light
            return;
        }
        if (b.getComponentID() == "tool")
        {
            // Tool buttons (piano roll / step sequencer): outlined in the tool colour; filled only while switched on / working.
            const auto r = b.getLocalBounds().toFloat().reduced(0.75f);
            const auto col = Palette::toolButton.withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.5f);
            if (b.getToggleState())
            {
                const float pulse = b.getProperties().getWithDefault("pulse", false)
                                        ? 0.5f + 0.5f * std::sin((float) juce::Time::getMillisecondCounterHiRes() * 0.006f) : 0.0f;
                g.setColour(down ? col.brighter(0.2f) : hover ? col.brighter(0.1f) : col.brighter(0.25f * pulse));
                g.fillRoundedRectangle(r, 6.0f);
            }
            else
            {
                if (down || hover)
                {
                    g.setColour(col.withAlpha(down ? 0.3f : 0.15f));
                    g.fillRoundedRectangle(r, 6.0f);
                }
                g.setColour(col);
                g.drawRoundedRectangle(r, 6.0f, 1.5f);
            }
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
            const auto icing = Palette::buttonOn.interpolatedWith(juce::Colours::white, 0.38f);
            if (b.getToggleState())
            {
                g.setColour(Palette::playButton.darker(0.8f));   // stop: a rounded dark-berry square
                g.fillRoundedRectangle(area.withSizeKeepingCentre(13.0f, 13.0f), 3.5f);
            }
            else
            {
                juce::Path tri;   // play: a triangle with softly rounded corners
                tri.addTriangle(c.x - 5.0f, c.y - 7.5f, c.x - 5.0f, c.y + 7.5f, c.x + 8.0f, c.y);
                g.setColour(juce::Colours::white);   // white triangle on the berry button
                g.fillPath(tri.createPathWithRoundedCorners(3.0f));
            }
        }
        else if (id == "rec")
        {
            // Red ring + dot; while recording the button is light icing and the dot pulses gently.
            const bool rec = b.getToggleState();
            const float pulse = rec ? 0.5f + 0.5f * std::sin((float) juce::Time::getMillisecondCounterHiRes() * 0.006f) : 0.0f;
            const float dotSize = 13.0f + 2.5f * pulse;
            g.setColour((rec ? juce::Colour(0xffe5484d) : juce::Colour(0xfff08a8a)).withAlpha(rec ? 0.6f + 0.4f * pulse : 1.0f));
            g.drawEllipse(area.withSizeKeepingCentre(21.0f, 21.0f), 1.6f);
            g.setColour(juce::Colour(0xffe5484d));
            g.fillEllipse(area.withSizeKeepingCentre(dotSize, dotSize));
        }
        else if (id == "metronome")
        {
            // A metronome: tapering body with a swinging arm and its weight.
            const auto c = area.getCentre();
            g.setColour(col);
            juce::Path body;
            body.startNewSubPath(c.x - 4.0f, c.y - 8.5f);
            body.lineTo(c.x + 4.0f, c.y - 8.5f);
            body.lineTo(c.x + 7.5f, c.y + 8.5f);
            body.lineTo(c.x - 7.5f, c.y + 8.5f);
            body.closeSubPath();
            g.strokePath(body.createPathWithRoundedCorners(1.5f), juce::PathStrokeType(1.6f));
            g.drawLine(c.x - 3.0f, c.y + 5.0f, c.x + 3.5f, c.y - 7.0f, 1.6f);   // the arm
            g.fillRoundedRectangle(c.x + 0.6f - 2.5f, c.y - 2.0f - 1.5f, 5.0f, 3.5f, 1.0f);   // its weight
            g.drawLine(c.x - 6.0f, c.y + 8.5f, c.x + 6.0f, c.y + 8.5f, 1.6f);
        }
        else
        {
            g.setColour(col);
            g.setFont(Palette::fs(13.5f));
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
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(19.0f), juce::Font::bold)));
            g.drawText(glyph, badge.toNearestInt(), juce::Justification::centred);
        }

        g.setColour(Palette::text);
        layout.draw(g, textArea.toFloat());
    }

    juce::Font getAlertWindowTitleFont() override   { return juce::Font(juce::FontOptions(Palette::fs(16.0f), juce::Font::bold)); }
    juce::Font getAlertWindowMessageFont() override { return juce::Font(juce::FontOptions(Palette::fs(14.0f))); }
    juce::Font getAlertWindowFont() override        { return juce::Font(juce::FontOptions(Palette::fs(14.0f))); }
    int getAlertWindowButtonHeight() override       { return 30; }

    juce::Font getTextButtonFont(juce::TextButton&, int) override { return juce::Font(juce::FontOptions(Palette::fs(13.5f))); }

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
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(22.0f), juce::Font::bold)));
        g.drawText(juce::String((int) s.getValue()), r.removeFromLeft(r.getWidth() - 40), juce::Justification::centredRight);
        g.setColour(Palette::dim.withAlpha(alpha));
        g.setFont(Palette::fs(11.0f));
        g.drawText("BPM", r.withTrimmedLeft(4), juce::Justification::centredLeft);
        // little arrows: this number can be dragged sideways
        if (s.isEnabled())
        {
            const float cy = (float) s.getHeight() - 8.0f, cx = (float) s.getWidth() * 0.5f;
            juce::Path p;
            p.addTriangle(cx - 20.0f, cy, cx - 14.0f, cy - 3.5f, cx - 14.0f, cy + 3.5f);
            p.addTriangle(cx + 20.0f, cy, cx + 14.0f, cy - 3.5f, cx + 14.0f, cy + 3.5f);
            g.setColour(Palette::dim.withAlpha(s.isMouseOverOrDragging() ? 0.9f : 0.45f));
            g.fillPath(p);
        }
    }
};
