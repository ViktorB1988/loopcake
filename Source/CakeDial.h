#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Palette.h"
#include "Sequencer.h"
#include "../engine/Song.h"

// The song seen from above like a cake: one slice per bar (coloured when a clip plays there,
// in the colour of the topmost track with a clip), and the playhead sweeping around it.
// Click a slice to jump to that bar.
class CakeDial : public juce::Component, public juce::SettableTooltipClient
{
public:
    CakeDial(const Song& s, Sequencer& q) : song(s), sequencer(q) { setTooltip("Song overview: one slice per bar. Click to jump."); }

    std::function<void(double beat)> onSeek;

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced(2.0f);
        const auto c = area.getCentre();
        const float radius = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f;

        const int bars = barCount();
        const float sweep = juce::MathConstants<float>::twoPi / (float) bars;
        const float gap = bars > 1 ? juce::jmin(0.06f, sweep * 0.25f) : 0.0f;

        for (int b = 0; b < bars; ++b)
        {
            int owner = -1;
            for (int t = 0; t < (int) song.tracks.size() && owner < 0; ++t)
                for (auto& clip : song.tracks[(size_t) t].clips)
                    if (clip.start < (b + 1) * song.barBeats() && clip.start + clip.length > b * song.barBeats()) { owner = t; break; }

            juce::Path slice;
            const float a0 = sweep * (float) b + gap, a1 = sweep * (float) (b + 1) - gap;
            slice.addPieSegment(area.withSizeKeepingCentre(radius * 2.0f, radius * 2.0f), a0, a1, 0.34f);
            g.setColour(owner >= 0 ? Palette::trackColour(effectiveColour(song.tracks[(size_t) owner])).withAlpha(0.85f) : Palette::control);
            g.fillPath(slice);
        }

        // playhead
        const double beat = juce::jmax(0.0, sequencer.getPositionBeats());
        const float angle = (float) std::fmod(beat / song.barBeats() / bars, 1.0) * juce::MathConstants<float>::twoPi;
        g.setColour(sequencer.isRecording() ? Palette::alert : Palette::playhead);
        g.drawLine(c.x + std::sin(angle) * radius * 0.30f, c.y - std::cos(angle) * radius * 0.30f,
                   c.x + std::sin(angle) * radius * 1.02f, c.y - std::cos(angle) * radius * 1.02f, 2.0f);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto c = getLocalBounds().toFloat().getCentre();
        float angle = std::atan2(e.position.x - c.x, -(e.position.y - c.y));
        if (angle < 0.0f)
            angle += juce::MathConstants<float>::twoPi;
        const int bar = (int) (angle / juce::MathConstants<float>::twoPi * (float) barCount());
        if (onSeek)
            onSeek(bar * song.barBeats());
    }

private:
    int barCount() const
    {
        double end = 0.0;
        for (auto& t : song.tracks)
            for (auto& c : t.clips)
                end = juce::jmax(end, c.start + c.length);
        return juce::jlimit(4, 32, (int) std::ceil(end / song.barBeats() - 1.0e-9));
    }

    const Song& song;
    Sequencer& sequencer;
};
