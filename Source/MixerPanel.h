#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Sequencer.h"
#include "../engine/Song.h"

// Mixer: one vertical strip per track with name, pan, level fader with meter, mute and an effects shortcut.
// Drag a fader or pan bar to set it, double-click to reset.
class MixerPanel : public juce::Component
{
public:
    MixerPanel(const Song& s, Sequencer& q) : song(s), sequencer(q) {}

    int armedTrack = 0;

    std::function<void(int track)> onSelectTrack;
    std::function<void(int track, float volume)> onSetVolume;
    std::function<void(int track, float pan)> onSetPan;
    std::function<void(int track, bool mute)> onSetMute;
    std::function<void(int track, bool solo)> onSetSolo;
    bool soloed[maxTracks] = {};   // set by the owner
    std::function<void(int track)> onOpenEffects;
    std::function<void(float volume)> onSetMaster;

    void setLevels(const float* trackLevels, float master)   // fed by the owner ~30 times a second
    {
        for (int t = 0; t < maxTracks; ++t) levels[t] = trackLevels[t];
        masterLevel = master;
        repaint();
    }

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override { dragTrack = -1; }
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    static constexpr int maxStripW = 100, minStripW = 64, gap = 4, masterTrack = -2;
    // Strips are 100 px wide; with many tracks they shrink so that every strip and the master still fit.
    int stripWidth() const
    {
        const int n = juce::jmax(8, (int) song.tracks.size());
        return juce::jlimit(minStripW, maxStripW, (getWidth() - 8 - maxStripW - 16) / n - gap);
    }

    enum class Part { none, name, pan, fader, mute, solo, fx };
    struct Hit { Part part = Part::none; int track = -1; };

    juce::Rectangle<int> strip(int t) const
    {
        if (t == masterTrack) return { getWidth() - maxStripW - 8, 6, maxStripW, getHeight() - 12 };
        const int sw = stripWidth();
        return { 8 + t * (sw + gap), 6, sw, getHeight() - 12 };
    }
    juce::Rectangle<int> nameRect(int t) const { auto s = strip(t); return { s.getX() + 8, s.getY() + 6, s.getWidth() - 16, 18 }; }
    juce::Rectangle<int> panRect(int t) const  { auto s = strip(t); return { s.getX() + 10, s.getY() + 46, s.getWidth() - 20, 12 }; }
    juce::Rectangle<int> faderArea(int t) const
    {
        auto s = strip(t);
        const int top = s.getY() + 66, bottom = s.getBottom() - 76;
        return { s.getX() + 10, top, s.getWidth() - 20, juce::jmax(20, bottom - top) };
    }
    juce::Rectangle<int> faderRect(int t) const { auto a = faderArea(t); return { a.getX() + 18, a.getY(), 14, a.getHeight() }; }
    juce::Rectangle<int> meterRect(int t) const { auto a = faderArea(t); return { a.getRight() - 34, a.getY(), 10, a.getHeight() }; }
    juce::Rectangle<int> muteRect(int t) const  { auto s = strip(t); return { s.getCentreX() - 23, s.getBottom() - 50, 22, 22 }; }
    juce::Rectangle<int> soloRect(int t) const  { auto s = strip(t); return { s.getCentreX() + 1, s.getBottom() - 50, 22, 22 }; }
    juce::Rectangle<int> fxRect(int t) const    { auto s = strip(t); return { s.getCentreX() - 30, s.getBottom() - 24, 60, 18 }; }

    Hit hitTest(juce::Point<int>) const;
    void setVolumeFromY(int t, int y);
    void setPanFromX(int t, int x);

    const Song& song;
    Sequencer& sequencer;
    float levels[maxTracks] {};
    float masterLevel = 0.0f;
    int dragTrack = -1;
    Part dragPart = Part::none;
};
