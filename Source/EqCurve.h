#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Song.h"
#include "Palette.h"

// The equalizer in the Sound view: the response as a curve with a point on it to drag for each of its four filters.
struct EqCurve : juce::Component
{
    std::function<Track*()> track;                      // whose equalizer (nullptr: none, the view is greyed out)
    std::function<void(const juce::String&)> onEdit;    // it was changed

    EqCurve()
    {
        setMouseClickGrabsKeyboardFocus(false);
        setRepaintsOnMouseActivity(false);
    }

    void paint(juce::Graphics& g) override
    {
        auto* t = track ? track() : nullptr;
        const Eq eq = t != nullptr ? t->eq : Eq();
        const float alpha = t == nullptr ? 0.35f : eq.on ? 1.0f : 0.5f;
        g.setColour(Palette::dim.withMultipliedAlpha(t == nullptr ? 0.5f : 1.0f));
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(11.0f), juce::Font::bold)));
        g.drawText("Equalizer", titleArea(), juce::Justification::centredLeft);
        g.setFont(Palette::fs(11.0f));
        g.setColour((eq.on ? Palette::accent : Palette::dim).withMultipliedAlpha(t == nullptr ? 0.35f : 1.0f));
        g.drawText(eq.on ? "On" : "Off", onArea(), juce::Justification::centred);
        g.setColour(Palette::dim.withMultipliedAlpha(t == nullptr ? 0.35f : 1.0f));
        g.drawText("Reset", resetArea(), juce::Justification::centred);

        const auto r = plot();
        g.setColour(Palette::bg);
        g.fillRoundedRectangle(r, 4.0f);
        g.setFont(Palette::fs(9.5f));
        for (const auto& [f, name] : { std::pair<float, const char*> { 100.0f, "100" }, { 1000.0f, "1k" }, { 10000.0f, "10k" } })
        {
            g.setColour(Palette::panelEdge.withAlpha(0.45f));
            g.fillRect(xOf(f), r.getY(), 1.0f, r.getHeight());
            g.setColour(Palette::dim.withAlpha(0.7f));
            g.drawText(name, (int) xOf(f) + 3, (int) r.getBottom() - 12, 28, 11, juce::Justification::left);
        }
        g.setColour(Palette::panelEdge);
        g.fillRect(r.getX(), yOf(0.0f), r.getWidth(), 1.0f);

        EqBiquad filters[Eq::bands];
        for (int b = 0; b < Eq::bands; ++b)
            filters[b] = EqBiquad::of(b, eq.freq[b], eq.gain[b], rate);
        juce::Path line;
        for (float x = r.getX(); x <= r.getRight(); x += 2.0f)
        {
            double db = 0.0;
            for (const auto& f : filters)
                db += f.response(freqAt(x), rate);
            const float y = juce::jlimit(r.getY(), r.getBottom(), yOf((float) db));
            if (x == r.getX())   // (Path::isEmpty stays true until there is a line)
                line.startNewSubPath(x, y);
            else
                line.lineTo(x, y);
        }
        g.setColour(Palette::accent.withMultipliedAlpha(alpha));
        g.strokePath(line, juce::PathStrokeType(2.0f));
        for (int b = 0; b < Eq::bands; ++b)
        {
            const auto p = pointOf(eq, b);
            g.setColour(b == dragged ? Palette::accent : Palette::rowWhite);
            g.fillEllipse(p.x - 5.0f, p.y - 5.0f, 10.0f, 10.0f);
            g.setColour(Palette::accent.withMultipliedAlpha(alpha));
            g.drawEllipse(p.x - 5.0f, p.y - 5.0f, 10.0f, 10.0f, 2.0f);
        }
        if (dragged >= 0)
        {
            const float f = eq.freq[dragged], db = eq.gain[dragged];
            g.setColour(Palette::text);
            g.setFont(Palette::fs(11.0f));
            g.drawText((f < 1000.0f ? juce::String(juce::roundToInt(f)) + " Hz" : juce::String(f / 1000.0f, 1) + " kHz")
                           + "  " + (db > 0.05f ? "+" : "") + juce::String(db, 1) + " dB",
                       r.toNearestInt().reduced(6, 3), juce::Justification::topRight);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        dragged = -1;
        auto* t = track ? track() : nullptr;
        if (t == nullptr)
            return;
        if (onArea().contains(e.getPosition()))
        {
            t->eq.on = ! t->eq.on;
            return edited("eq on");
        }
        if (resetArea().contains(e.getPosition()))
        {
            t->eq = Eq();
            return edited("eq reset");
        }
        float best = 14.0f;
        for (int b = 0; b < Eq::bands; ++b)
            if (const float d = pointOf(t->eq, b).getDistanceFrom(e.position); d < best)
            {
                best = d;
                dragged = b;
                grab = pointOf(t->eq, b) - e.position;   // the point does not jump to the mouse
            }
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        auto* t = track ? track() : nullptr;
        if (t == nullptr || dragged < 0)
            return;
        const auto r = plot();
        const auto to = e.position + grab;
        t->eq.on = true;
        t->eq.freq[dragged] = juce::jlimit(Eq::lowest, Eq::highest, freqAt(to.x));
        // The gain that brings the line, with what the other filters add there, under the mouse.
        // (A shelf is only half way up at its own frequency.)
        const float wanted = (r.getCentreY() - to.y) / (r.getHeight() * 0.5f - 6.0f) * Eq::maxGain;
        const float others = totalAt(t->eq, t->eq.freq[dragged], dragged);
        const float share = dragged == 0 || dragged == Eq::bands - 1 ? 2.0f : 1.0f;
        t->eq.gain[dragged] = juce::jlimit(-Eq::maxGain, Eq::maxGain, (wanted - others) * share);
        edited("eq point " + juce::String(dragged));
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        dragged = -1;
        repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override   // a point goes back to flat
    {
        auto* t = track ? track() : nullptr;
        if (t == nullptr)
            return;
        for (int b = 0; b < Eq::bands; ++b)
            if (pointOf(t->eq, b).getDistanceFrom(e.position) < 14.0f)
            {
                t->eq.gain[b] = 0.0f;
                t->eq.freq[b] = Eq().freq[b];
                return edited("eq point " + juce::String(b));
            }
    }

private:
    static constexpr double rate = 48000.0;   // the curve is all but the same at other rates

    juce::Rectangle<int> titleArea() const { return { 2, 0, getWidth() - 90, 18 }; }
    juce::Rectangle<int> onArea() const    { return { getWidth() - 84, 0, 34, 18 }; }
    juce::Rectangle<int> resetArea() const { return { getWidth() - 46, 0, 46, 18 }; }
    juce::Rectangle<float> plot() const    { return getLocalBounds().toFloat().withTrimmedTop(22.0f); }
    float xOf(float freq) const
    {
        const auto r = plot();
        return r.getX() + 6.0f + (r.getWidth() - 12.0f) * (float) (std::log(freq / Eq::lowest) / std::log(Eq::highest / Eq::lowest));
    }
    float freqAt(float x) const
    {
        const auto r = plot();
        return Eq::lowest * std::pow(Eq::highest / Eq::lowest, (x - r.getX() - 6.0f) / juce::jmax(1.0f, r.getWidth() - 12.0f));
    }
    float yOf(float db) const
    {
        const auto r = plot();
        return r.getCentreY() - db / Eq::maxGain * (r.getHeight() * 0.5f - 6.0f);
    }
    // The height of the line at `freq` (dB), leaving out filter `without`.
    static float totalAt(const Eq& eq, double freq, int without = -1)
    {
        double db = 0.0;
        for (int b = 0; b < Eq::bands; ++b)
            if (b != without)
                db += EqBiquad::of(b, eq.freq[b], eq.gain[b], rate).response(freq, rate);
        return (float) db;
    }
    juce::Point<float> pointOf(const Eq& eq, int b) const   // on the line
    {
        const auto r = plot();
        return { xOf(eq.freq[b]), juce::jlimit(r.getY(), r.getBottom(), yOf(totalAt(eq, eq.freq[b]))) };
    }
    void edited(const juce::String& key)
    {
        if (onEdit)
            onEdit(key);
        repaint();
    }

    int dragged = -1;
    juce::Point<float> grab;   // from the mouse to the point being dragged
};
