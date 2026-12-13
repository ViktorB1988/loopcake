#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Sequencer.h"
#include "../engine/Song.h"

// Linear timeline: bar ruler, one lane per track (header with name, instrument, mute and level),
// clips with a note preview, the take being recorded, held keys, and the playhead.
//   Drag a clip to move it (snaps to beats, can change track). Double-click a track name to rename it.
//   Click the instrument name under a track name to change the instrument.
class TimelineComponent : public juce::Component
{
public:
    TimelineComponent(const Song& s, Sequencer& q);
    void applyColours();   // (re)sets the widget colours from the current Palette theme

    std::function<void(double beat)> onSeek;
    std::function<void()> onOpenClip;                  // double-click on a clip
    std::function<void(int track, int clip)> onSelect; // a track was armed and/or a clip selected (clip -1 = none)
    std::function<void(int track, bool mute)> onSetMute;
    std::function<void(int track, float volume)> onSetVolume;
    std::function<void(int track, std::vector<AutoPoint> points)> onSetAutomation;
    std::function<void(std::vector<std::pair<int, int>> clips, double delta)> onMoveClips;   // several highlighted clips dragged sideways
    std::function<void(int track)> onToggleTrack;   // the highlighted track's header was clicked again: un-highlight it
    std::function<void(int track, int colour)> onSetTrackColour;   // -1 = default colour
    std::function<void(int track, bool collapsed)> onSetCollapsed;   // fold / unfold a track
    std::function<void(int track, juce::Rectangle<int> screenArea)> onOpenArp;   // ARP button clicked
    std::function<void(int track, juce::Rectangle<int> screenArea)> onOpenEnv;   // ENV button clicked   // volume line edited
    std::function<void(float volume)> onSetMaster;
    std::function<void(int track, float pan)> onSetPan;   // -1 .. +1
    std::function<void(int track)> onDeleteTrack;
    std::function<void(int track, int semitones)> onTransposeTrack;   // move all notes of the track (adjust key)
    std::function<void()> onAddTrack;
    std::function<void(int track, int which, float value)> onSetFilter;   // which: 0 = cutoff/tone, 1 = resonance/decay
    std::function<void(int track)> onPickInstrument;
    std::function<void(int track)> onPickEffect;   // opens the add-effect dropdown
    std::function<void(int track, const juce::String& name)> onRenameTrack;
    std::function<void(int fromTrack, int clip, int toTrack, double newStart)> onMoveClip;
    std::function<void(int track, int clip, double newStart, double newEnd)> onTrimClip;   // dragged a clip's left or right edge

    double heldSince[128] {}, heldStartBeat[128] {};
    double clipSnap = 1.0;             // grid for moving / trimming clips, follows the piano roll's snap setting
    float meterLevels[maxTracks] {};   // 0 .. 1, set by the owner ~30 times a second
    // Keys held on the controller grow as a note from where they were pressed until they are released.
    void trackHeldNotes()
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        for (int p = 0; p < 128; ++p)
        {
            if (sequencer.isNoteHeld(p))
            {
                if (heldSince[p] == 0.0) { heldSince[p] = now; heldStartBeat[p] = sequencer.getPositionBeats(); }
            }
            else
                heldSince[p] = 0.0;
        }
    }
    void deselectEverything();   // no clip and no track highlighted
    void repaintMeters() { repaint(0, 0, headerW, getHeight()); }

    int armedTrack = 0;         // receives live MIDI and new recordings; -1 = no track is highlighted
    bool lit(int t) const { return t == armedTrack; }   // the highlighted track is drawn at full strength; with no highlight all tracks look like "not highlighted"
    int selectedClipTrack = 0;  // track of the selected clip
    int editTrack = -1, editClip = -1;   // clip open in the piano roll: everything else is dimmed (-1 = none)
    int selectedClip = -1;      // -1 = none
    std::vector<std::pair<int, int>> extraSel;   // more highlighted clips (track, clip), added with Shift+click; selectedClip is the main one
    bool isSelected(int t, int i) const
    {
        if (t == selectedClipTrack && i == selectedClip) return true;
        for (const auto& p : extraSel) if (p.first == t && p.second == i) return true;
        return false;
    }
    std::vector<std::pair<int, int>> allSelected() const
    {
        std::vector<std::pair<int, int>> v;
        if (selectedClip >= 0) v.emplace_back(selectedClipTrack, selectedClip);
        v.insert(v.end(), extraSel.begin(), extraSel.end());
        return v;
    }

    // Take being recorded right now (absolute beats), drawn in the armed track while recording.
    bool showLive = false;
    double liveStart = 0.0;
    std::vector<Note> liveNotes;

    void followPlayhead();
    int countdown = 0;         // 3, 2, 1 during a count-in, otherwise 0 (drawn large over the lanes)
    juce::Point<int> effectAnchor(int t) const { return { headerW - 44, laneTop(t) + 36 }; }
    juce::Point<int> instrumentAnchor(int t) const { return { 8, laneTop(t) + (laneHeight(t) >= 56 ? 36 : 24) }; }   // just under the instrument name
    void startRename(int t) { beginRename(t); }   // F2 / menu
    void scrollToPlayhead();   // bring the position line into view (J key)
    void resetView() { viewStart = 0.0; }

    // Zoom keeps the playhead (if visible) or the middle of the view in place. factor 0 = back to the default.
    void zoomBy(double factor)
    {
        const double visible = (getWidth() - headerW) / ppb;
        const double head = sequencer.getPositionBeats();
        const double anchor = (head >= viewStart && head <= viewStart + visible) ? head : viewStart + visible * 0.5;
        const double frac = (anchor - viewStart) / visible;
        ppb = factor == 0.0 ? 40.0 : juce::jlimit(minPpb, 240.0, ppb * factor);
        viewStart = juce::jmax(minViewStart, anchor - frac * (getWidth() - headerW) / ppb);
        repaint();
    }

    void paint(juce::Graphics&) override;
    void resized() override;
    // False while nothing visible in the lanes has changed since the last call (playing without a new note starting or ending),
    // so that the lanes are not redrawn thirty times a second for nothing. The position line is drawn on its own (see PlayheadOverlay).
    bool needsFullRepaint();
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    // The position line lives in its own transparent layer: moving it repaints only a thin strip.
    struct PlayheadOverlay : public juce::Component
    {
        explicit PlayheadOverlay(TimelineComponent& o) : owner(o) { setInterceptsMouseClicks(false, false); }
        void paint(juce::Graphics& g) override { owner.paintPlayhead(g); }
        TimelineComponent& owner;
    };
    void paintPlayhead(juce::Graphics&);
    void tickPlayhead();
    double playheadBeat() const;
    PlayheadOverlay overlay { *this };
    juce::VBlankAttachment vblank { &overlay, [this] { tickPlayhead(); } };
    int shownX = -1000, shownBottom = 0;
    bool shownRec = false;
    juce::uint64 lastSoundSig = 0;

    static constexpr int headerW = 164, rulerH = 28;
    static constexpr double minViewStart = 0.0, minPpb = 2.0;

    int numTracks() const { return (int) song.tracks.size(); }
    static constexpr int collH = 31;   // height of a collapsed track
    bool isCollapsed(int t) const { return t >= 0 && t < numTracks() && song.tracks[(size_t) t].collapsed; }
    // While recording on a track that already has clips, the take being recorded has its own lane from the start.
    int liveLane() const
    {
        return showLive && armedTrack >= 0 && armedTrack < numTracks() && !isCollapsed(armedTrack) && !song.tracks[(size_t) armedTrack].clips.empty()
                   ? laneCountOf(song.tracks[(size_t) armedTrack]) : 0;
    }
    int laneCount(int t) const
    {
        if (t < 0 || t >= numTracks() || isCollapsed(t))
            return 1;
        const int n = laneCountOf(song.tracks[(size_t) t]);
        return t == armedTrack && liveLane() > 0 ? juce::jmax(n, liveLane() + 1) : n;
    }
    int laneH() const     // height of an expanded track's first lane: the rest of the space is shared between the tracks
    {
        int collapsed = 0, rows = 0;   // rows: every expanded track counts once per take lane
        for (int i = 0; i < numTracks(); ++i)
        {
            if (isCollapsed(i)) ++collapsed;
            else rows += laneCount(i);
        }
        return juce::jlimit(40, 92, (int) (0.5 * (getHeight() - rulerH - collapsed * collH) / juce::jmax(1, rows)));   // slim tracks
    }
    int laneHeight(int t) const { return isCollapsed(t) ? collH : laneH(); }          // first lane (with the header controls)
    int blockH(int t) const { return laneHeight(t) * laneCount(t); }                 // every take lane is as high as the first
    int laneTop(int t) const
    {
        int y = rulerH;
        for (int i = 0; i < t; ++i)
            y += blockH(i);
        return y;
    }
    int clipTop(int t, int lane) const { return laneTop(t) + juce::jmax(0, lane) * laneHeight(t); }
    int clipRowH(int t, int) const { return laneHeight(t); }
    int laneAtY(int t, int y) const
    {
        return juce::jlimit(0, laneCount(t) - 1, (y - laneTop(t)) / juce::jmax(1, laneHeight(t)));
    }
    int trackAt(int y) const
    {
        if (y < rulerH)
            return -1;
        int top = rulerH;
        for (int i = 0; i < numTracks(); ++i)
        {
            top += blockH(i);
            if (y < top)
                return i;
        }
        return numTracks();   // below the last track
    }
    juce::Rectangle<int> collapseRect(int t) const   { return { 4, laneTop(t) + 4, 16, 16 }; }

    juce::Rectangle<int> nameRect(int t) const       { return { 22, laneTop(t) + 4, headerW - 104, 18 }; }
    juce::Rectangle<int> arpRect(int t) const        { return { headerW - 82, laneTop(t) + 3, 28, 16 }; }   // opens the arpeggiator popup
    juce::Rectangle<int> autoRect(int t) const       { return { headerW - 52, laneTop(t) + 3, 18, 16 }; }   // toggle: edit the volume line
    float autoY(int t, float v) const { const float top = (float) laneTop(t) + 9.0f, bot = (float) (laneTop(t) + laneHeight(t) - 14); return bot - v * (bot - top); }
    float autoValueAt(int t, float y) const { const float top = (float) laneTop(t) + 9.0f, bot = (float) (laneTop(t) + laneHeight(t) - 14); return juce::jlimit(0.0f, 1.0f, (bot - y) / (bot - top)); }
    bool toggleOnUp = false;
    bool dragGroup = false, groupMoving = false;   // several highlighted clips are being dragged
    double groupGrab = 0.0, groupDelta = 0.0;
    int collapseTrack = -1, collapseClip = -1;      // a click on one of several highlighted clips (no drag) keeps just that one   // the highlighted clip was clicked: a plain click removes the highlight
    bool autoEdit[maxTracks] = {};
    int autoDragTrack = -1, autoDragIdx = -1;
    juce::Rectangle<int> instrumentRect(int t) const { return { 10, laneTop(t) + 21, headerW - 98, 14 }; }
    juce::Rectangle<int> envRect(int t) const        { return { headerW - 84, laneTop(t) + 21, 36, 14 }; }   // opens the envelope popup
    juce::Rectangle<int> fxRect(int t) const         { return { headerW - 44, laneTop(t) + 21, 36, 14 }; }
    juce::Rectangle<int> muteRect(int t) const       { return { headerW - 30, laneTop(t) + 3, 22, 16 }; }
    juce::Rectangle<int> volumeRect(int t) const     { return { 8, laneTop(t) + juce::jmin(38, laneHeight(t) - 14), 62, 8 }; }
    juce::Rectangle<int> panRect(int t) const        { return { 78, laneTop(t) + juce::jmin(38, laneHeight(t) - 14), headerW - 86, 8 }; }
    void setPanFromX(int track, int x);
    int panDragTrack = -1;
    juce::Rectangle<int> filterRect(int t, int which) const { return { 8, laneTop(t) + 54 + which * 18, headerW - 16, 14 }; }
    bool showFilters(int t) const { return !isCollapsed(t) && laneH() >= 88 && song.tracks[(size_t) t].instrument != Instrument::vst; }   // plugins have their own controls
    void setFilterFromX(int t, int which, int x);
    void setVolumeFromX(int track, int x);
    juce::Rectangle<int> masterRect() const { return { headerW - 50, 9, 42, 10 }; }
    int filterDragTrack = -1, filterDragWhich = 0;

    float beatToX(double beat) const { return (float) (headerW + (beat - viewStart) * ppb); }
    double xToBeat(float x) const    { return viewStart + (x - headerW) / ppb; }
    void seekTo(float x, double grid = 1.0);
    bool nearPlayhead(int x, int y) const;
    bool draggingHead = false;

    void beginRename(int t);
    void commitRename();

    const Song& song;
    Sequencer& sequencer;
    double viewStart = 0.0;
    float shownBase = 48.0f, shownSpan = 36.0f;   // eased pitch range of the lanes
    double lastRangeMs = 0.0;
    bool shownInit = false;
    double ppb = 40.0;   // pixels per beat
    int volumeDragTrack = -1;
    bool masterDrag = false;

    // clip dragging
    int dragTrack = -1, dragClip = -1;
    double dragGrab = 0.0;            // beats between the clip start and where it was grabbed
    bool dragMoving = false;
    int trimMode = 0;                 // 0 none, 1 dragging the left edge, 2 the right edge
    double trimStart = 0.0, trimEnd = 0.0;
    int edgeAt(int x, int y, int& track, int& clip) const;   // 1 / 2 if (x,y) is on a clip's left / right edge
    int ghostTrack = 0;
    double ghostStart = 0.0;
    juce::Point<int> downPos;

    juce::TextEditor nameEditor;
    int renamingTrack = -1;
};
