#pragma once

#include "ClipGroup.h"
#include <functional>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Sequencer.h"
#include "SteadyBeat.h"
#include "../engine/Song.h"

// Step sequencer for one clip: a grid of 16th-note steps. Every row is a drum pad (drum machine) or a pitch (all other
// instruments; only the notes of the chosen key when the key lock is on). Click a cell to switch a step on or off, drag to paint,
// right-click a step to cycle its loudness. It edits the same notes as the piano roll, so both views always agree.
class StepSequencer : public juce::Component, private juce::ScrollBar::Listener
{
public:
    StepSequencer(Song& s, Sequencer& q);

    std::function<void()> onChanged;                  // song edited: publish it
    std::function<void()> onClose;                    // the × at the top right
    std::function<void(int pitch, bool on)> onAudition;
    std::function<int()> keyMask;                     // key lock mask (0 = off)
    std::function<double()> latencySeconds;           // audio output delay: the display waits for the sound
    std::function<void(double beat)> onSeek;          // click in the ruler: move the position line
    int usedPitch = -1, rowUses = 0;                  // the selected row (highlighted; -1 = none) and how often one was clicked or edited
    bool reveal = false;                              // the selected row is to be scrolled into view
    void showRow(int pitch);                          // selects a row from outside (the Launchkey) and scrolls to it
    std::function<int(int track)> onCreateClip;       // makes an empty one-bar clip on the track; returns its index (or -1)

    bool keepHeadCentred = false;   // setting "Follow line"
    bool noteLooping = false;       // single notes are looped: the others are silent and stay dark
    void setClip(int track, int index);
    // Neither a track nor a clip is selected: the view is empty.
    void setNothingSelected(bool none) { if (none != nothing) { nothing = none; resized(); repaint(); } }
    void setGroup(const std::vector<std::pair<int, int>>& members, int mainTrack, int mainClip);   // several highlighted clips edited together
    void reload();
    bool inGroup() const { return group.active; }
    bool takeOwnEdit() { const bool b = ownEdit; ownEdit = false; return b; }
    int getTrack() const { return trackIndex; }
    int getClip() const { return clipIndex; }
    void applyColours();
    void zoomX(double factor, float anchorX);         // wider / narrower columns around a point (factor 0 = reset)
    void zoomY(double factor);
    double getScrollStep() const { return scrollStep; }
    int getScrollRow() const { return (int) scrollY; }
    void setScroll(double step, int y) { scrollStep = juce::jmax(0.0, step); scrollY = (float) juce::jmax(0, y); needsCentre = false; updateScrollBar(); repaint(); }
    int getCellW() const { return cellW; }
    int getRowH() const { return rowH; }
    void setZoom(int cell, int row) { cellW = juce::jlimit(8, 90, cell); rowH = juce::jlimit(12, 48, row); repaint(); }                        // taller / shorter rows (factor 0 = reset)
    double gridBeats() const { return unit(); }       // width of one column in beats (the Grid button)
    double newStepLength() const;                     // length of the steps that are added (the Step button)
    bool recording = false;                           // step recording is on: the highlighted column is red

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    bool hasSelection() const { return selectedIndex() >= 0; }
    bool deleteSelected();   // removes the highlighted step; false when none
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    static constexpr int labelW = 92, toolH = 28, rulerH = 18, sbH = 12;
    int rowH = 22, cellW = 26;   // zoom: width of a column and height of a row in pixels

    struct Row { int pitch; juce::String label; bool drum; };

    Clip* clip();
    bool nothing = false;
    const Clip* clip() const;
    bool isDrums() const;
    double contentBeats() const;                      // what the grid shows: one pattern of a looped clip, else the whole clip
    int numSteps() const { return juce::jmax(1, (int) std::ceil(contentBeats() / unit() - 1.0e-9)); }
    void buildRows();
    juce::Rectangle<int> gridArea() const { return { labelW, toolH + rulerH, getWidth() - labelW, getHeight() - toolH - rulerH - sbH }; }
    float stepX(double step) const { return (float) labelW + (float) ((step - scrollStep) * cellW); }
    int rowAt(float y) const;
    int stepAt(float x) const;
    int findNote(int row, int step) const;            // note that starts in this cell, or -1
    void addNote(int row, int step);
    void removeNote(int index);
    ClipGroup group;
    int reorderPad = -1, reorderDownY = 0;
    bool reordering = false;
    bool panning = false;   // middle mouse button held: drag to move around
    double panStep = 0.0;
    float panY = 0.0f;
    bool ownEdit = false;
    void changed()
    {
        if (group.active)
        {
            group.commit(song);
            ownEdit = true;
        }
        if (onChanged)
            onChanged();
    }
    void audition(int pitch);
    void seekFromX(float x);
    void updateScrollBar();
    void scrollBarMoved(juce::ScrollBar*, double newStart) override { scrollStep = newStart; repaint(); }
    void changeBars(int delta);

    Song& song;
    Sequencer& sequencer;
    int trackIndex = -1, clipIndex = -1;
    double arpBeat = -1.0;              // position in the clip as heard now (see tick)
    juce::uint64 shownArpNotes = 0;     // which notes are lit by the arpeggiator
    bool arpPlaysClip() const;
    float noteLevel(const Note& n, double rel) const;
    std::vector<Row> rows;
    double scrollStep = 0.0;
    float scrollY = 0.0f;
    bool needsCentre = true;

    int gridIndex = 1;                                // column width: 1/32, 1/16, 1/8, 1/4 note
    static constexpr double unitBeats[4] = { 0.125, 0.25, 0.5, 1.0 };
    double unit() const { return unitBeats[gridIndex]; }       // one column, in beats
    int perBeat() const { return juce::jmax(1, (int) std::lround(1.0 / unit())); }   // columns per beat
    enum class Drag { none, add, erase, velocity, seek, move, reorder, pending } drag = Drag::none;   // pending: pressed on an empty step, waiting for the long press that adds a note
    int lastRow = -1, lastStep = -1;
    int pressSerial = 0;
    bool dirtyDuringDrag = false;
    int moveIndex = -1, grabOffset = 0;   // grabOffset: steps between the clicked cell and the start of the dragged note
    void showNoteMenu(const juce::MouseEvent&);
    bool hasSel = false;   // the clicked step is highlighted; Delete / Backspace removes it
    int selPitch = 0;
    double selStart = 0.0;
    int selectedIndex() const;
    bool isSelectedRow(int r) const
    {
        const auto& row = rows[(size_t) r];
        return usedPitch >= 0 && (row.drum ? drumIndex(row.pitch) == drumIndex(usedPitch) : row.pitch == usedPitch);
    }

    void tick();                                      // every screen refresh: moves the highlighted column
    double currentStep();                             // position of the playhead in steps (-1 = outside the pattern)
    SteadyBeat steady;
    int shownStep = -2;
    bool shownPlaying = false;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };

    juce::TextButton lengthButton, quantizeButton, clearButton, barsLess, barsMore;
    juce::TextButton closeButton { juce::String::charToString(0x00d7) };
    juce::ScrollBar hScroll { false };
};
