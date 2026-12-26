#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Palette.h"

// A button with a picture in place of "Dock right" / "Dock bottom" / "Undock"; the words are its tooltip.
struct DockButton : juce::TextButton
{
    enum class Icon { right, bottom, undock };

    void set(Icon i)
    {
        icon = i;
        setTooltip(i == Icon::right ? "Dock right" : i == Icon::bottom ? "Dock bottom" : "Undock");
        repaint();
    }

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        getLookAndFeel().drawButtonBackground(g, *this, findColour(juce::TextButton::buttonColourId), hover, down);
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre(13.0f, 11.0f);
        g.setColour(Palette::text);
        if (icon == Icon::undock)
        {
            // a window coming loose: an open frame and an arrow out of its corner
            juce::Path p;
            p.startNewSubPath(r.getX() + 4.0f, r.getY() + 2.0f);
            p.lineTo(r.getX(), r.getY() + 2.0f);
            p.lineTo(r.getX(), r.getBottom());
            p.lineTo(r.getRight() - 3.0f, r.getBottom());
            p.lineTo(r.getRight() - 3.0f, r.getBottom() - 4.0f);
            p.startNewSubPath(r.getX() + 5.0f, r.getBottom() - 4.0f);
            p.lineTo(r.getRight(), r.getY());
            p.startNewSubPath(r.getRight() - 5.0f, r.getY());
            p.lineTo(r.getRight(), r.getY());
            p.lineTo(r.getRight(), r.getY() + 5.0f);
            g.strokePath(p, juce::PathStrokeType(1.4f));
        }
        else
        {
            // a window with the part filled where the view goes
            g.drawRoundedRectangle(r, 1.5f, 1.2f);
            auto window = r;
            g.fillRect(icon == Icon::right ? window.removeFromRight(5.0f) : window.removeFromBottom(4.5f));
        }
    }

    Icon icon = Icon::right;
};
