#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Palette.h"

// A popup window is held back until it has drawn itself: Windows would show it blank and white for a moment (Main.cpp).
void revealWhenPainted(juce::Component& window);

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

    // ---- Dialogs (AlertWindow): same dark purple as the app, rounded buttons, and no bigger than their content.
    static constexpr int alertPad = 16, alertTop = 14, alertButtonH = 30;

    static juce::Font alertTitleFont()   { return juce::Font(juce::FontOptions(Palette::fs(16.0f), juce::Font::bold)); }
    static juce::Font alertMessageFont() { return juce::Font(juce::FontOptions(Palette::fs(14.0f))); }

    static juce::TextLayout alertText(const juce::String& title, const juce::String& message, int width)
    {
        juce::AttributedString text;
        text.append(title, alertTitleFont(), Palette::text);
        if (message.isNotEmpty())
        {
            text.append("\n \n", alertMessageFont().withHeight(6.0f), Palette::text);
            text.append(message, alertMessageFont(), Palette::text);
        }
        juce::TextLayout layout;
        layout.createLayout(text, (float) width);
        return layout;
    }

    // Shrinks a dialog to what it holds. Call it when its fields and buttons are in (`labelled`: the fields have captions).
    static void compactAlert(juce::AlertWindow& a, const juce::String& message, bool labelled = false)
    {
        revealWhenPainted(a);
        std::vector<juce::TextEditor*> fields;
        std::vector<juce::TextButton*> buttons;
        for (auto* c : a.getChildren())
        {
            if (auto* field = dynamic_cast<juce::TextEditor*>(c)) fields.push_back(field);
            if (auto* button = dynamic_cast<juce::TextButton*>(c)) buttons.push_back(button);
        }
        a.getProperties().set("message", message);

        float textW = juce::GlyphArrangement::getStringWidth(alertTitleFont(), a.getName());
        for (const auto& line : juce::StringArray::fromLines(message))
            textW = juce::jmax(textW, juce::GlyphArrangement::getStringWidth(alertMessageFont(), line));
        int buttonsW = -8;
        for (auto* button : buttons)
            buttonsW += juce::jmax(80, button->getWidth()) + 8;
        const int least = juce::jmax(buttonsW + 2 * alertPad, fields.empty() ? 220 : 300);
        const int w = juce::jlimit(least, juce::jmax(440, least), (int) std::ceil(textW) + 2 * alertPad + 4);
        const int textH = (int) std::ceil(alertText(a.getName(), message, w - 2 * alertPad).getHeight());
        const int fieldH = labelled ? 48 : 34;
        const int h = alertTop + textH + (int) fields.size() * fieldH + 14 + alertButtonH + alertTop;
        a.setBounds(a.getBounds().withSizeKeepingCentre(w, h));

        int y = alertTop + textH + 8;
        for (auto* field : fields)
        {
            field->setBounds(alertPad, y + fieldH - 28, w - 2 * alertPad, 24);
            y += fieldH;
        }
        int x = w - alertPad - buttonsW;
        for (auto* button : buttons)
        {
            const int bw = juce::jmax(80, button->getWidth());
            button->setBounds(x, h - alertTop - alertButtonH, bw, alertButtonH);
            x += bw + 8;
        }
    }

    juce::AlertWindow* createAlertWindow(const juce::String& title, const juce::String& message, const juce::String& button1,
                                         const juce::String& button2, const juce::String& button3, juce::MessageBoxIconType icon,
                                         int numButtons, juce::Component* associated) override
    {
        auto* window = juce::LookAndFeel_V4::createAlertWindow(title, message, button1, button2, button3, icon, numButtons, associated);
        compactAlert(*window, message);
        return window;
    }

    void drawAlertBox(juce::Graphics& g, juce::AlertWindow& a, const juce::Rectangle<int>& textArea, juce::TextLayout& layout) override
    {
        const auto bounds = a.getLocalBounds().toFloat();
        g.setColour(Palette::bg);
        g.fillRect(bounds);
        g.setColour(Palette::control);
        g.drawRect(bounds, 1.0f);

        g.setColour(Palette::text);
        if (a.getProperties().contains("message"))
            alertText(a.getName(), a.getProperties()["message"].toString(), a.getWidth() - 2 * alertPad)
                .draw(g, bounds.withTrimmedTop((float) alertTop).reduced((float) alertPad, 0.0f));
        else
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
