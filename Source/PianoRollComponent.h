#pragma once

#include "ClipGroup.h"
#include "../engine/DrumKit.h"
#include <functional>
#include <set>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Sequencer.h"
#include "../engine/Song.h"

// Piano roll for one clip. Mouse: double-click empty = add note, double-click note = delete,
// drag = move, drag right edge = resize, drag empty = rubber-band select, shift = add to selection.
// Keys: Delete, Q (quantize selection, or all), L (equal length), Ctrl+A, arrows (transpose / nudge selection).
// Ripple checkbox that shows the inverted state (and is dimmed) while Alt is held.
class RippleToggle : public juce::ToggleButton
{
public:
    using juce::ToggleButton::ToggleButton;
    bool showInverted = false;
    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        if (!showInverted)
        {
            juce::ToggleButton::paintButton(g, over, down);
            return;
        }
        const bool real = getToggleState();
        setToggleState(!real, juce::dontSendNotification);
        juce::ToggleButton::paintButton(g, over, down);
        setToggleState(real, juce::dontSendNotification);
    }
};

class PianoRollComponent : public juce::Component, private juce::ScrollBar::Listener, private juce::Timer
{
public:
    PianoRollComponent(Song& s, Sequencer& q);
    void applyColours();   // (re)sets the widget colours from the current Palette theme

    std::function<void()> onChanged;                    // song edited: publish it
    std::function<int(int track)> onCreateClip;         // a click into the empty grid: a new clip for the track (-1: not now)
    std::function<void(double beat, int what)> onLoopMark;   // beat-number menu (song position): 0 = loop starts here, 1 = ends here, 2 = clear
    double loopFrom = -1.0, loopTo = -1.0;                   // the loop range set that way (song position, -1: not set)
    std::function<void(int track, int clip, std::vector<int> notes)> onLoopNotes;   // "Loop selected note"
    std::function<void()> onStopNoteLoop;
    std::function<void()> onClose;                      // the × at the top right
    bool noteLooping = false;
    std::function<void(int pitch, bool on)> onAudition; // preview a note
    std::function<void(int track)> onToggleArp;                                  // ARP button: arpeggiator on / off
    std::function<void(int track, juce::Rectangle<int> screenArea)> onOpenArp;   // opens the track's arpeggiator popup

    void setClip(int track, int index);
    // Neither a track nor a clip is selected: the view is empty.
    void setNothingSelected(bool none) { if (none != nothing) { nothing = none; resized(); repaint(); } }
    bool animating() const { return pickingTemplate || pickingGap; }   // a banner pulses: keep redrawing
    void followHead();   // scrolls so the position line is in the middle (while it is inside what is being edited)
    // Several highlighted clips at once: their notes are shown and edited together (the first one is the "main" clip).
    void setGroup(const std::vector<std::pair<int, int>>& members, int mainTrack, int mainClip);
    void reload();                         // after the song changed from outside: shows the same clip(s) again
    bool inGroup() const { return group.active; }
    bool takeOwnEdit() { const bool b = ownEdit; ownEdit = false; return b; }
    int getClip() const { return clipIndex; }
    int getTrack() const { return trackIndex; }
    std::function<double()> latencySeconds;   // audio output delay (notes lit by the arpeggiator wait for the sound)
    int getSnapIndex() const { return snapIndex; }
    bool getCloseGap() const { return closeGapToggle.getToggleState(); }
    bool getAskedAboutGap() const { return askedAboutGap; }
    void setAskedAboutGap(bool b) { askedAboutGap = b; }
    void setCloseGap(bool b) { closeGapToggle.setToggleState(b, juce::dontSendNotification); }
    void setSnapIndex(int i)
    {
        snapIndex = juce::jlimit(0, 3, i);
        snapButton.setButtonText(juce::String("Snap ") + snapNames[snapIndex]);
    }
    // Zoom, saved with the settings: columns (1 = the whole clip fits) and row height (0 = fitted to the notes automatically).
    double getZoomX() const { return zoomX; }
    int getRowZoom() const { return userRowH ? rowH : 0; }
    void setZoom(double zx, int rowZoom) { zoomX = juce::jlimit(0.3, 32.0, zx); keepZoomX = true; userRowH = rowZoom > 0; if (userRowH) rowH = juce::jlimit(8, 36, rowZoom); repaint(); }
    int getContextMode() const { return contextMode; }
    void setContextMode(int m) { contextMode = juce::jlimit(0, 2, m); updateContextButton(); repaint(); }
    double getViewStart() const { return viewStart; }
    int getTopPitch() const { return topPitch; }
    void setScroll(double start, int top) { viewStart = start; topPitch = top; needsCentre = false; clampView(); repaint(); }   // restores the saved view
    void evenGaps();          // asks for a template gap (click between two notes), then calls applyTemplateGap
    void applyTemplateGap(double gap);   // the same gap between all notes / chords, in time order
    void equalizeLengths();   // give the selected notes (or all) the length of the earliest one
    bool handleKey(const juce::KeyPress&);

    void resized() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void modifierKeysChanged(const juce::ModifierKeys&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    enum class Drag { none, move, resize, resizeStart, rubber, key, playhead, velocity, stretch };

    static constexpr int toolH = 22, rulerH = 44, sbH = 12, velH = 56;   // velH: velocity lane at the bottom   // keyW(): slim label gutter (no keyboard drawing)

    double outputDelay() const;
    double heardBeat() const;
    Clip* clip();
    const Clip* clip() const;
    // Without a clip the grid is shown all the same: `blank` stands for the clip a click would start, while painting
    // and while working out where a click went (and only then).
    bool prepareBlank();
    Clip blank;
    bool showBlank = false;
    bool nothing = false;
    juce::uint32 startedClipMs = 0;   // the second click of a double-click must not delete the note just made
    double ppb() const;
    bool isDrumTrack() const { return trackIndex >= 0 && trackIndex < (int) song.tracks.size() && song.tracks[(size_t) trackIndex].instrument == Instrument::drums; }
    int keyW() const { return isDrumTrack() ? 112 : 44; }   // label gutter; drum names (with a colour swatch) need more room
    float xOf(double beat) const { return (float) (keyW() + (beat - viewStart) * ppb()); }
    double beatAt(float x) const { return viewStart + (x - keyW()) / ppb(); }
    // Rows: on drum tracks the 16 pads (keys 36..51) can be put in any order, so a row is a "display pitch" (= the key itself otherwise).
    int dispOf(int pitch) const
    {
        if (isDrumTrack() && pitch >= drumFirstNote && pitch < drumFirstNote + drumPads)
            return drumFirstNote + drumSlotOfPad(song.tracks[(size_t) trackIndex], pitch - drumFirstNote);
        return pitch;
    }
    int pitchOfDisp(int d) const
    {
        if (isDrumTrack() && d >= drumFirstNote && d < drumFirstNote + drumPads)
            return drumFirstNote + drumPadAtSlot(song.tracks[(size_t) trackIndex], d - drumFirstNote);
        return d;
    }
    int pitchAt(float y) const   { return pitchOfDisp(topPitch - (int) std::floor((y - rulerH) / (float) rowH)); }
    float yOf(int pitch) const   { return (float) (rulerH + (topPitch - dispOf(pitch)) * rowH); }
    int visibleRows() const      { return juce::jmax(1, (getHeight() - rulerH - sbH - velH) / rowH); }
    double snap() const          { return snaps[(size_t) snapIndex]; }
    int hitNote(float x, float y) const;
    juce::Rectangle<float> noteRect(const Note&) const;

    void scrollBarMoved(juce::ScrollBar*, double newStart) override { viewStart = newStart; clampView(); repaint(); }
    void updateScrollBar();
    void arpeggiate(int pattern);                     // chords (notes starting together) become a run of single notes
    void copyNotes(bool cut);
    void pasteNotes();                                // right after the copied notes (or the previous paste)
    std::vector<Note> noteClipboard;                  // starts relative to the earliest copied note
    int copyTrack = -1, copyClip = -1, pasteTrack = -1, pasteClip = -1;   // where the notes came from / where they were last pasted
    double copyAbs = 0.0;                             // song position of the earliest copied note
    double copyEnd = 0.0, lastPasteEnd = -1.0;       // where the copied notes end / where the last paste ended
    int velTop() const { return getHeight() - sbH - velH; }
    void paintVelocity(juce::Graphics& g);
    int velocityBarAt(float x) const;                 // note whose velocity bar is at x, or -1
    void setVelocityFromY(float y);
    void rampVelocity(bool crescendo);
    void splitNotes(int parts);   // parts > 0: that many equal pieces; 0: pieces of one grid step
    int velTarget = -1;
    void transposeBy(int semitones);
    void toggleMute(int hitNote);                    // mutes / unmutes the selected notes (or just the one that was hit)                 // selected notes (or all)
    void showContextMenu(const juce::MouseEvent& e);
    void addChord(const std::vector<int>& intervals);   // stack notes above every selected note
    void suitableChord();                                // diatonic triad in the key the clip's notes suggest
    void applyTemplateLength(double len, bool ripple);
    int gapFirst = -1;              // Even gaps: the first of the two template notes, once clicked
    bool pickingGap = false;        // Even gaps is waiting for a click on the template gap
    bool pickingTemplate = false;   // Equal length is waiting for a click on the template note
    void timerCallback() override;
    void clampView();
    void centreOnNotes();
    void growToHold(double noteEnd);   // the edited clip grows to hold a note that ends at noteEnd
    void finishEdit();
    void audition(int pitch);
    void seekToX(float x);
    bool onNoteStart(const Note& n, float x) const;   // is x on the left-edge handle (shortens / lengthens from the front)?
    bool onNoteEnd(const Note& n, float x) const;   // is x on the right-edge (length) handle of the note?
    void nudgeLengths(int direction);              // [ and ] : shorter / longer by one snap step
    void zoomXAt(double factor, float anchorX);
    void zoomYBy(double factor);
    void deleteSelected();
    void quantize();

    Song& song;
    Sequencer& sequencer;
    int trackIndex = 0, clipIndex = -1;
    ClipGroup group;
    void updateCursor(int x, int y, bool ctrl);
    int reorderPad = -1, reorderDownY = 0;   // dragging a drum label in the gutter
    bool reordering = false;
    int middleNote = -1;    // the note under the mouse when the middle button went down (a click without moving mutes it)
    bool panning = false;   // middle mouse button held: drag to move around
    double panViewStart = 0.0;
    int panTopPitch = 0;
    bool ownEdit = false;
    std::set<int> selection;

    static constexpr double snaps[] = { 1.0, 0.5, 0.25, 0.125 };
    static constexpr const char* snapNames[] = { "1/4", "1/8", "1/16", "1/32" };
    int snapIndex = 2;
    juce::TextButton barsLess { "- bar" }, barsMore { "+ bar" };
    void stretchClip(double factor);   // all notes and the clip itself get longer / shorter (the clip plays slower / faster)
    double highlightBeat = -1.0;       // clip-relative start of the beat whose ruler menu is open (-1: none)
    void removeBeat(double from);   // takes one beat (starting at 'from', clip-relative) out of the clip; the later notes move left
    void changeBars(int delta);   // the clip gets one bar longer / shorter
    juce::TextButton snapButton, quantizeNotesButton { "Quantize" }, equalButton { "Equal length" }, gapButton { "Even gaps" }, arpButton { "ARP" }, arpMoreButton { juce::String::fromUTF8("\xE2\x96\xBE") }, othersButton { "Show other clips" };
    juce::TextButton closeButton { juce::String::charToString(0x00d7) };
    int contextMode = 1;   // 0 = nothing faint behind the notes, 1 = the track's other clips, 2 = other clips and the other tracks
    void updateContextButton();
    RippleToggle closeGapToggle { "Ripple" };   // deleting a note pulls the later notes back
    void removeNotes(std::vector<int> indices);
    void closeGapsAfter(std::vector<Note> removed);
    bool askedAboutGap = false;   // the "fill the gap?" question is shown only for the very first deletion (saved)

    // Zoom: horizontal is a multiple of "whole clip fits"; vertical is the row height in pixels.
    juce::ScrollBar hScroll { false };   // horizontal scroll through the clip
    double zoomX = 1.0, viewStart = 0.0;   // viewStart = first visible beat of the clip
    int rowH = 14;
    bool userRowH = false, keepZoomX = false;   // set once the user (or the saved settings) chose a zoom: it then stays across clips

    int topPitch = 84;
    bool needsCentre = false;

    Drag drag = Drag::none;
    bool dirty = false;
    std::vector<std::pair<int, Note>> original;   // selected notes at drag start
    std::vector<std::pair<int, Note>> others;     // unselected notes at drag start (for ripple)
    double dragLen = -1.0;                        // length of the clip when the drag began (it grows when notes are pushed past its end)
    std::vector<double> guides;                   // beats where an edge of a dragged note lines up with an edge of another note (drawn as lines)
    void updateGuides(bool starts, bool ends);
    double downBeat = 0.0, anchorStart = 0.0;   // anchorStart: start of the note that was grabbed
    double anchorEnd = 0.0;                   // where the grabbed note ended when the drag began
    static constexpr double viewPad = 12.0;   // beats you can scroll past either end of the clip (to see the neighbouring clips)
    double snapAbs(double relBeat) const;     // nearest grid line, counted from the song's beat 0 (not from the clip start)
    int downPitch = 0, lastPitch = -1, auditionPitch = -1, auditionToken = 0;
    juce::Point<float> rubberStart, rubberEnd;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PianoRollComponent)
};
