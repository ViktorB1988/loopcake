#pragma once

#include <functional>
#include <set>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Sequencer.h"
#include "Song.h"

// Piano roll for one clip. Mouse: double-click empty = add note, double-click note = delete,
// drag = move, drag right edge = resize, drag empty = rubber-band select, shift = add to selection.
// Keys: Delete, Q (quantize selection, or all), L (equal length), Ctrl+A, arrows (transpose / nudge selection).
class PianoRollComponent : public juce::Component
{
public:
    PianoRollComponent(Song& s, Sequencer& q);

    std::function<void()> onChanged;                    // song edited: publish it
    std::function<void(int pitch, bool on)> onAudition; // preview a note

    void setClip(int track, int index);
    int getClip() const { return clipIndex; }
    int getTrack() const { return trackIndex; }
    int getSnapIndex() const { return snapIndex; }
    void setSnapIndex(int i)
    {
        snapIndex = juce::jlimit(0, 3, i);
        snapButton.setButtonText(juce::String("Snap ") + snapNames[snapIndex]);
    }
    void equalizeLengths();   // give the selected notes (or all) the length of the earliest one
    bool handleKey(const juce::KeyPress&);

    void resized() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    enum class Drag { none, move, resize, rubber, key, playhead };

    static constexpr int keyW = 44, rulerH = 22;   // keyW: slim label gutter (no keyboard drawing)

    Clip* clip();
    const Clip* clip() const;
    double ppb() const;
    float xOf(double beat) const { return (float) (keyW + (beat - viewStart) * ppb()); }
    double beatAt(float x) const { return viewStart + (x - keyW) / ppb(); }
    int pitchAt(float y) const   { return topPitch - (int) std::floor((y - rulerH) / (float) rowH); }
    float yOf(int pitch) const   { return (float) (rulerH + (topPitch - pitch) * rowH); }
    int visibleRows() const      { return juce::jmax(1, (getHeight() - rulerH) / rowH); }
    double snap() const          { return snaps[(size_t) snapIndex]; }
    int hitNote(float x, float y) const;
    juce::Rectangle<float> noteRect(const Note&) const;

    void clampView();
    void centreOnNotes();
    void finishEdit();
    void audition(int pitch);
    void seekToX(float x);
    void zoomXAt(double factor, float anchorX);
    void zoomYBy(double factor);
    void deleteSelected();
    void quantize();

    Song& song;
    Sequencer& sequencer;
    int trackIndex = 0, clipIndex = -1;
    std::set<int> selection;

    static constexpr double snaps[] = { 1.0, 0.5, 0.25, 0.125 };
    static constexpr const char* snapNames[] = { "1/4", "1/8", "1/16", "1/32" };
    int snapIndex = 2;
    juce::TextButton snapButton, equalButton { "Equal length" };

    // Zoom: horizontal is a multiple of "whole clip fits"; vertical is the row height in pixels.
    double zoomX = 1.0, viewStart = 0.0;   // viewStart = first visible beat of the clip
    int rowH = 14;

    int topPitch = 84;
    bool needsCentre = false;

    Drag drag = Drag::none;
    bool dirty = false;
    std::vector<std::pair<int, Note>> original;   // selected notes at drag start
    double downBeat = 0.0;
    int downPitch = 0, lastPitch = -1, auditionPitch = -1;
    juce::Point<float> rubberStart, rubberEnd;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PianoRollComponent)
};
