#pragma once

#include "Palette.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Sequencer.h"
#include "SteadyBeat.h"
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

    std::function<void(int track)> onOpenSound;   // the "Sound" button in a track header
    std::function<void(double beat)> onSeek;
    std::function<void()> onOpenClip;                  // double-click on a clip
    std::function<void(int track, int clip)> onSelect; // a track was armed and/or a clip selected (clip -1 = none)
    std::function<void(int track, bool mute)> onSetMute;
    bool vividClips = false;   // "different colour per track" is on: clips are drawn with more colour
    std::function<void(int section)> onRenameSection;
    std::function<void(int section)> onLoopSection;
    std::function<void(int section)> onDeleteSection;
    std::function<void(int section)> onDuplicateSection;
    std::function<void(int section, double delta)> onMoveSection;   // a section dragged sideways (beats)
    double secDownBeat = 0.0;   // grab point inside the section (pixels)
    float secGhostX = 0.0f;
    int secDrag = -1;           // section whose name tab is being dragged
    double secDragDelta = 0.0;
    std::function<void(int section)> onToggleSection;   // collapse / expand
    bool inCollapsedSection(int t, const Clip& c) const
    {
        for (const auto& sc : song.sections)
            if (sc.collapsed && t >= sc.firstTrack && t <= sc.lastTrack && c.start < sc.end - 1.0e-9 && c.start + c.length > sc.start + 1.0e-9)
                return true;
        return false;
    }
    std::function<void(int track, bool solo)> onSetSolo;   // S button: only soloed tracks play
    bool soloed[maxTracks] = {};   // set by the owner
    std::pair<int, int> clipSolo { -1, -1 };   // set by the owner: the clip that is temporarily the only one played (marked with an S)
    std::function<void(int track, int clip)> onMiddleClickClip;   // middle click on a clip
    unsigned soloedLanes[maxTracks] = {};   // set by the owner: bit n = take lane n of the track is soloed
    std::function<void(int track, int lane, bool solo)> onSetLaneSolo;   // long press on an empty spot of a lane
    bool anySolo() const { for (int t = 0; t < numTracks(); ++t) if (soloed[t] || soloedLanes[t] != 0) return true; return false; }
    // Does this clip sound? Highlighted clips play alone; else soloed tracks; else everything.
    bool clipSounds(int t, int i) const
    {
        // highlighting a clip does not change what is played: the position line decides
        if (t >= 0 && t < numTracks() && i >= 0 && i < (int) song.tracks[(size_t) t].clips.size() && song.tracks[(size_t) t].clips[(size_t) i].muted)
            return false;
        if (anySolo() && !soloed[t] && t >= 0 && t < numTracks() && i >= 0 && i < (int) song.tracks[(size_t) t].clips.size())
        {
            const int lane = song.tracks[(size_t) t].clips[(size_t) i].lane;
            return lane < 32 && ((soloedLanes[t] >> lane) & 1u) != 0;
        }
        return trackSounds(t);
    }
    // How strongly track `t` is sounding right now (0..1): for the pads of a controller.
    float trackActivity(int t);
    bool trackSounds(int t) const
    {
        return !anySolo() || soloed[t] || soloedLanes[t] != 0;
    }
    std::function<void(int track, float volume)> onSetVolume;
    std::function<void(int track, int lane, float volume)> onSetLaneVolume;   // a lane's own fader (lanes below the first)
    std::function<void(int track, int lane, std::vector<AutoPoint> points)> onSetAutomation;   // lane -1: the track line, -2: clear every lane line
    std::function<void(std::vector<std::pair<int, int>> clips, double delta, int dTrack, int dLane)> onMoveClips;   // several highlighted clips dragged
    std::function<void(int track)> onToggleTrack;   // the highlighted track's header was clicked again: un-highlight it
    std::function<void()> onClipMenu;   // right-click on a clip (the clip, or the group it belongs to, is highlighted)
    bool deselectingClip = false;   // true while onSelect reports "clip un-highlighted by clicking it again"
    // A track changed place in the list: the view settings kept per track number follow it.
    void trackMoved(int from, int to)
    {
        auto follow = [&](auto* arr)
        {
            const auto keep = arr[from];
            if (from < to) for (int k = from; k < to; ++k) arr[k] = arr[k + 1];
            else           for (int k = from; k > to; --k) arr[k] = arr[k - 1];
            arr[to] = keep;
        };
        follow(autoMode);
        for (int k = std::min(from, to); k <= std::max(from, to); ++k)
            for (auto& v : pulse[k]) v = 0.0f;   // the waves start fresh
    }
    std::function<void(int from, int to)> onMoveTrack;   // a track header was dragged to another place in the list
    std::function<void(int track)> onAddLane;
    std::function<void(int track, int lane)> onDeleteLane;
    std::function<void(int track, int colour)> onSetTrackColour;   // -1 = default colour
    std::function<void(int track, bool collapsed)> onSetCollapsed;   // fold / unfold a track
    std::function<void(int track)> onToggleArp;                                  // ARP button: arpeggiator on / off
    std::function<void(int track, juce::Rectangle<int> screenArea)> onOpenArp;   // ARP button clicked
    // Where the ARP and ENV buttons of a track are on screen (the Track menu opens the same popups there).
    juce::Rectangle<int> arpScreenArea(int t) const { return arpRect(t).getUnion(arpMoreRect(t)).translated(getScreenX(), getScreenY()); }
    std::function<void(float volume)> onSetMaster;
    std::function<void(int track, float pan)> onSetPan;   // -1 .. +1
    std::function<void(int track)> onDeleteTrack;
    std::function<void(int track, int lane)> onCopySound, onPasteSound;   // lane -1: the whole track
    bool canPasteSound = false;
    std::function<void(int track)> onSaveFavourite;   // the track's sound, to be kept for all projects
    std::function<void(int track, int semitones)> onTransposeTrack;   // move all notes of the track (adjust key)
    std::function<void()> onAddTrack;
    std::function<void(double beat, int what)> onLoopMark;  // right-click on the ruler: 0 = the loop starts here, 1 = ends here, 2 = clear
    double loopFrom = -1.0, loopTo = -1.0;                  // the loop range set with those (-1: not set)
    std::vector<std::pair<int, int>> loopClips;             // the clips Loop repeats right now: labelled LOOP
    int loopTrack = -1, loopLane = -1;                      // the track (lane -1) or take lane Loop is set on: LOOP in its header
    std::function<void(int track, int lane)> onLoopScope;   // switch Loop on a track or lane on / off
    bool headerPicked = false;   // the last click was on a track's header: Loop then means the whole track
    int pickedLane = 0;          // the take lane last clicked (header or empty space)
    std::function<void(double beat)> onAddMarker;           // right-click on the ruler
    std::function<void(int bar)> onRemoveBar;               // right-click on the ruler: remove that bar (0-based index)
    std::function<void(double beat)> onRemoveBeat;          // right-click on the ruler: remove the beat that starts there
    std::function<void(int track, int lane, double beat)> onLaneMenu;   // right-click on an empty spot of a lane
    // Something dragged in from a panel: where it would land (track == number of tracks: a new one), and its outline there.
    bool dropSpot(juce::Point<int> p, int& t, int& lane, double& beat) const
    {
        if (! isShowing() || p.x < headerW || p.x >= getWidth() || p.y < rulerH || p.y >= getHeight() - bottomCover)
            return false;
        t = trackAt(p.y);
        if (t < 0)
            return false;
        lane = t < numTracks() && ! isCollapsed(t) ? laneAtY(t, p.y) : 0;
        beat = juce::jmax(0.0, std::floor(xToBeat((float) p.x) / grid()) * grid());
        return true;
    }
    void showDropPreview(int t, int lane, double beat, double length)
    {
        dropTrack = t; dropLane = lane; dropBeat = beat; dropLength = length;
        juce::Component::repaint();
    }
    void clearDropPreview()
    {
        if (dropLength > 0.0)
        {
            dropLength = 0.0;
            juce::Component::repaint();
        }
    }
    void paintOverChildren(juce::Graphics& g) override
    {
        if (dropLength <= 0.0)
            return;
        const bool fresh = dropTrack >= numTracks();
        const float y = (float) (fresh ? laneTop(numTracks()) : clipTop(dropTrack, dropLane));
        const float h = (float) (fresh ? 40 : laneHeight(dropTrack));
        const juce::Rectangle<float> r(beatToX(dropBeat), y + 2.0f, wpx(dropBeat, dropLength), h - 4.0f);
        g.setColour(Palette::accent.withAlpha(0.25f));
        g.fillRoundedRectangle(r, 5.0f);
        g.setColour(Palette::accent);
        g.drawRoundedRectangle(r, 5.0f, 1.5f);
    }
    void highlight(const std::vector<std::pair<int, int>>& clips);      // highlights exactly these clips
    void highlightFrom(double beat);                                    // every clip that starts at or after `beat`
    std::function<void(int marker, double beat)> onMoveMarker;   // a marker flag was dragged
    std::function<void(int marker)> onRenameMarker;
    std::function<void(int marker)> onDeleteMarker;
    std::function<void(int marker, int times)> onRepeatSection;   // repeat the section that starts at the marker
    std::function<void(int track, int lane, bool muted)> onSetLaneMute;   // the M button of a lane below the first
    std::function<void(int track, int lane, int what)> onLaneSetting;   // 0 tone, 1 envelope, 2 pan, 3 effects, 4 back to the track's
    std::function<void(int track, int which, float value)> onSetFilter;   // which: 0 = cutoff/tone, 1 = resonance/decay
    std::function<void(int track)> onPickInstrument;
    std::function<void(int track)> onClickInstrument;   // its name in the header
    std::function<void(int track)> onPickEffect;   // opens the add-effect dropdown
    std::function<void(int track, const juce::String& name)> onRenameTrack;
    std::function<void(int track, int clip, const juce::String& name)> onRenameClip;   // double-click on a clip's title
    std::function<void(int fromTrack, int clip, int toTrack, double newStart, int lane)> onMoveClip;   // lane: the take lane it was dropped on
    std::function<void(int track, int clip, double newStart, double newEnd)> onTrimClip;   // dragged a clip's left or right edge

    double heldSince[128] {}, heldStartBeat[128] {};
    double clipSnap = 1.0;             // coarsest grid for moving / trimming clips, follows the piano roll's snap setting
    // The grid at this zoom: clipSnap, halved for as long as a step stays about 10 pixels wide (down to 1/32 beat).
    double grid() const
    {
        double g = clipSnap;
        while (g > 1.0 / 32.0 && g * 0.5 * ppb >= 10.0)
            g *= 0.5;
        return g;
    }
    float meterLevels[maxTracks] {};   // 0 .. 1, set by the owner ~30 times a second
    float sliderLevels[maxTracks] {};  // the same, smoothed, as the volume sliders show it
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
    void setBottomCover(int c) { c = juce::jmax(0, c); if (c != bottomCover) { bottomCover = c; clampScroll(); repaint(); } }
    int trackHeight = 80;   // height of a track lane in pixels (View > Track height)
    double getViewStart() const { return viewStart; }
    int getScrollY() const { return scrollY; }
    void setScroll(double start, int y) { viewStart = juce::jmax(minViewStart, start); scrollY = juce::jmax(0, y); clampScroll(); repaint(); }
    double getPpb() const { return ppb; }
    void setPpb(double p) { ppb = juce::jlimit(minPpb, 240.0, p); repaint(); }
    void setTrackHeight(int h) { trackHeight = juce::jlimit(40, 160, h); clampScroll(); repaint(); }
    void ensureTrackVisible(int t)   // scrolls just enough to bring a track fully into view
    {
        if (t < 0 || t >= numTracks()) return;
        const int top = laneTop(t) + scrollY - rulerH, bottom = top + blockH(t);   // in scroll-free coordinates
        const int viewH = viewportH();
        if (top < scrollY) scrollY = top;
        else if (bottom + 10 > scrollY + viewH) scrollY = bottom + 10 - viewH;
        clampScroll();
        repaint();
    }
    void repaintMeters()
    {
        for (int t = 0; t < maxTracks; ++t)   // the sliders glide after the level: a soft rise, a slow fall
        {
            float& shown = sliderLevels[t];
            shown += (meterLevels[t] - shown) * (meterLevels[t] > shown ? 0.22f : 0.07f);
            if (shown < 0.002f && meterLevels[t] < 0.002f)
                shown = 0.0f;
        }
        repaint(0, 0, headerW, getHeight());
    }

    int armedTrack = 0;         // receives live MIDI and new recordings; -1 = no track is highlighted
    bool lit(int t) const { return t == armedTrack; }   // only the highlighted track is drawn at full strength (a highlighted clip does not light up its track by itself); with no highlight all tracks look like "not highlighted"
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
    int liveLaneOverride = -1;   // >= 0: the take being recorded is drawn on this lane (S was pressed: it stays on the start lane)
    std::vector<Note> liveNotes;

    bool noteLooping = false;  // single notes are looped: the others are silent and stay dark
    bool followHead = false;   // setting: while playing, the view scrolls so the position line stays in the middle
    void followPlayhead();
    // The position bar while it is held with the mouse (dragged or just pressed): its beat, else -1.
    double heldHeadBeat() const { return draggingHead ? headBeatHeld : -1.0; }
    double headBeatHeld = 0.0;
    int countdown = 0;         // 3, 2, 1 during a count-in, otherwise 0 (drawn large over the lanes)
    juce::Point<int> laneFxAnchor(int t, int lane) const { const auto r = laneBtnRect(t, lane, 2); return { r.getX(), r.getBottom() + 2 }; }   // just under a lane's FX button
    juce::Point<int> effectAnchor(int t) const { return { headerW - 44, laneTop(t) + headerRow(t, 36, 44) }; }
    juce::Point<int> instrumentAnchor(int t) const { return { 8, laneTop(t) + (laneHeight(t) >= 56 ? headerRow(t, 36, 44) : 24) }; }   // just under the instrument name
    void startRename(int t) { beginRename(t); }   // F2 / menu
    void startRenameClip(int t, int i) { beginRenameClip(t, i); }   // clip menu
    void scrollToPlayhead();   // bring the position line into view (J key)
    void showBeat(double beat);   // scrolls sideways when that beat is out of view
    void resetView() { viewStart = 0.0; shownInit = false; }   // (a different project: the note range jumps to its new place instead of gliding)

    // Zoom keeps the playhead (if visible) or the middle of the view in place. factor 0 = back to the default.
    void zoomBy(double factor)
    {
        const double visible = (getWidth() - headerW) / ppb;
        const double head = warp(sequencer.getPositionBeats());
        const double anchor = (head >= viewStart && head <= viewStart + visible) ? head : viewStart + visible * 0.5;
        const double frac = (anchor - viewStart) / visible;
        ppb = factor == 0.0 ? 40.0 : juce::jlimit(minPpb, 240.0, ppb * factor);
        viewStart = juce::jmax(minViewStart, anchor - frac * (getWidth() - headerW) / ppb);
        repaint();
    }

    void paint(juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override { markDirty(); }
    void visibilityChanged() override { markDirty(); }

    // Everything the lanes show is drawn into a cached image; only the parts that were repainted are redrawn there.
    // The position line and the waves repaint the overlay every frame, which then only copies the image (cheap).
    // These shadow Component::repaint so that every repaint of the timeline itself marks its area as changed.
    void repaint() { markDirty(); juce::Component::repaint(); }
    void repaint(int x, int y, int w, int h) { markDirty({ x, y, w, h }); juce::Component::repaint(x, y, w, h); }
    void repaint(juce::Rectangle<int> r) { markDirty(r); juce::Component::repaint(r); }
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
    void paintContent(juce::Graphics&);
    void markDirty() { dirty.clear(); dirty.add(getLocalBounds()); }
    void markDirty(juce::Rectangle<int> r) { dirty.add(r); }
    juce::Image cache;
    double paintMs = 0.0, paintEndMs = 0.0;   // how long the last redraw took, and when it ended
    float cacheScale = 1.0f;
    juce::RectangleList<int> dirty;
    void paintPlayhead(juce::Graphics&);
    void paintRulerBand(juce::Graphics&);
    void paintScrollBar(juce::Graphics&);
    void tickPlayhead();
    double playheadBeat();
    float noteLevel(int track, int clip, int pitch, double start, double length, double head) const;
    SteadyBeat steady;
public:
    std::function<double()> latencySeconds;   // audio output delay: the position line waits for the sound
private:
    PlayheadOverlay overlay { *this };
    juce::VBlankAttachment vblank { &overlay, [this] { tickPlayhead(); } };
    int shownX = -1000, shownBottom = 0;
    static constexpr int maxLanesShown = 16;
    int headerDownLane = -1;   // lane under the mouse when an empty spot was pressed
    int headerDownT = -1, headerDownY = 0, headerDropIdx = -1;   // pressing a track header: a click, or a drag to reorder the tracks
    bool headerDragging = false, headerLongFired = false, downOnEmpty = false, holdCancelled = false;   // downOnEmpty: pressed on an empty part of the track (not its header)
    int emptyPrevClip = -1;
    juce::uint32 headerDownMs = 0;
    float drawnPulse[maxTracks][maxLanesShown] = {};   // as last drawn: the waves move 20 times a second, not on every refresh
    double waveMs = 0.0;
    bool waveDirty[maxTracks] = {};
    float pulse[maxTracks][maxLanesShown] = {};     // 0 .. 1: how strongly a track's background wave shows while it is audible (smoothed; drawn in the overlay)
    bool shownRec = false;
    juce::uint64 clipSoloSig = 0;   // highlighted clips + playing: when it changes the dimming / hint is redrawn
    juce::uint64 trackSoundSig[maxTracks] = {};

    static constexpr int minHeaderW = 184, maxHeaderW = 420, rulerH = 40;   // two rows: bar numbers, and the beats within each bar
    int headerW = minHeaderW;                     // the track / lane header: dragged at its right edge
public:
    void setHeaderWidth(int w) { headerW = juce::jlimit(minHeaderW, maxHeaderW, w); resized(); repaint(); }
    int getHeaderWidth() const { return headerW; }
private:
    bool headerDrag = false;
    int headerDownW = 0;
    bool onHeaderEdge(int x, int y) const { return y >= rulerH && x >= headerW - 4 && x <= headerW + 1; }
    static constexpr double minViewStart = 0.0, minPpb = 2.0;

    int numTracks() const { return (int) song.tracks.size(); }
    static constexpr int collH = 31;   // height of a collapsed track
    bool isCollapsed(int t) const { return t >= 0 && t < numTracks() && song.tracks[(size_t) t].collapsed; }
    // While recording on a track that already has clips, the take being recorded has its own lane from the start.
    int liveLane() const
    {
        if (showLive && liveLaneOverride >= 0)
            return liveLaneOverride;
        return showLive && armedTrack >= 0 && armedTrack < numTracks() && !isCollapsed(armedTrack) && !song.tracks[(size_t) armedTrack].clips.empty()
                   ? newTakeLane(song.tracks[(size_t) armedTrack]) : 0;
    }
    int laneCount(int t) const
    {
        if (t < 0 || t >= numTracks() || isCollapsed(t))
            return 1;
        const int n = laneCountOf(song.tracks[(size_t) t]);
        return t == armedTrack && liveLane() > 0 ? juce::jmax(n, liveLane() + 1) : n;
    }
    int laneH() const { return trackHeight; }   // height of an expanded track's first lane: fixed, the tracks scroll when they do not fit
    int laneHeight(int t) const { return isCollapsed(t) ? collH : laneH(); }          // first lane (with the header controls)
    int blockH(int t) const { return laneHeight(t) * laneCount(t); }                 // every take lane is as high as the first
    int laneTop(int t) const
    {
        int y = rulerH - scrollY;
        for (int i = 0; i < t; ++i)
            y += blockH(i);
        return y;
    }
    int clipTop(int t, int lane) const { return laneTop(t) + (isCollapsed(t) ? 0 : juce::jmax(0, lane) * laneHeight(t)); }
    // Is a clip on `clipLane` in the row under a point of lane `lane`? A folded track shows all its lanes in one row.
    bool inRow(int t, int clipLane, int lane) const { return isCollapsed(t) || clipLane == lane; }
    int clipRowH(int t, int) const { return laneHeight(t); }
    int laneAtY(int t, int y) const
    {
        return juce::jlimit(0, laneCount(t) - 1, (y - laneTop(t)) / juce::jmax(1, laneHeight(t)));
    }
    int trackAt(int y) const
    {
        if (y < rulerH)
            return -1;
        int top = rulerH - scrollY;
        for (int i = 0; i < numTracks(); ++i)
        {
            top += blockH(i);
            if (y < top)
                return i;
        }
        return numTracks();   // below the last track
    }
    // From this lane height on the header rows are spread out; lower lanes keep them close together.
    bool roomy(int t) const { return !isCollapsed(t) && laneH() >= 76; }
    int headerRow(int t, int close, int spread) const { return roomy(t) ? spread : close; }
    juce::Rectangle<int> collapseRect(int t) const   { return { 4, laneTop(t) + headerRow(t, 4, 7), 16, 16 }; }

    static constexpr int drumIconW = 19;   // left of a drum track's name
    // The LOOP chip in the header: beside the track's name, or beside "Lane N".
    juce::Rectangle<int> loopChipRect(int t) const
    {
        if (loopLane >= 1 && ! isCollapsed(t))
            return { 70, clipTop(t, loopLane) + headerRow(t, 4, 8) + 2, 34, 12 };
        const int w = loopLane == 0 ? 48 : 34;
        return { nameRect(t).getRight() - w, nameRect(t).getY() + 3, w, 12 };
    }
    bool hasLoopChip(int t) const { return t == loopTrack && (loopLane < 1 || isCollapsed(t) || (laneHeight(t) >= 56 && loopLane < laneCount(t))); }
    juce::Rectangle<int> nameRect(int t) const       { return { 22, laneTop(t) + headerRow(t, 4, 7), headerW - 96, 18 }; }
    // Take lanes below the first have their own small button row in the header: Pan, ARP, Sound (lit when the lane has its own).
    juce::Rectangle<int> laneSoloRect(int t, int lane) const { return { buttonsRight() - 50, clipTop(t, lane) + headerRow(t, 3, 7), 18, 16 }; }
    juce::Rectangle<int> laneMuteRect(int t, int lane) const { return { buttonsRight() - 30, clipTop(t, lane) + headerRow(t, 3, 7), 22, 16 }; }
    juce::Rectangle<int> laneBtnRect(int t, int lane, int k) const   // 0 Pan, 1 ARP, 2 Sound: under the track's ARP and Sound
    {
        static constexpr int fromRight[3] = { 129, 90, 50 }, width[3] = { 35, 35, 42 };
        return { buttonsRight() - fromRight[k], clipTop(t, lane) + headerRow(t, 22, 32), width[k], 14 };
    }
    juce::Rectangle<int> arpRect(int t) const        { return { buttonsRight() - 90, laneTop(t) + headerRow(t, 21, 29), 24, 14 }; }   // arpeggiator on / off
    juce::Rectangle<int> arpMoreRect(int t) const    { return { buttonsRight() - 65, laneTop(t) + headerRow(t, 21, 29), 11, 14 }; }    // little arrow: opens the arpeggiator popup
    juce::Rectangle<int> autoRect(int t) const       { return { buttonsRight() - 70, laneTop(t) + headerRow(t, 3, 6), 18, 16 }; }   // toggle: edit the volume line
    // Volume lines: a track with one lane has one line over its whole height; with several lanes every lane has its own line (in its row).
    bool perLane(int t) const { return laneCount(t) > 1; }
    int autoLaneAt(int t, int y) const { return perLane(t) ? laneAtY(t, y) : -1; }
    const std::vector<AutoPoint>& autoPts(int t, int lane) const { return lane < 0 ? song.tracks[(size_t) t].volumeAuto : laneAutoOf(song.tracks[(size_t) t], lane); }
    float autoTop(int t, int lane) const { return (float) (lane < 0 ? laneTop(t) : clipTop(t, lane)) + 9.0f; }
    float autoBot(int t, int lane) const { return (float) ((lane < 0 ? laneTop(t) + blockH(t) : clipTop(t, lane) + laneHeight(t)) - 14); }
    float autoY(int t, int lane, float v) const { const float top = autoTop(t, lane), bot = autoBot(t, lane); return bot - v * (bot - top); }
    float autoValueAt(int t, int lane, float y) const { const float top = autoTop(t, lane), bot = autoBot(t, lane); return juce::jlimit(0.0f, 1.0f, (bot - y) / (bot - top)); }
    bool toggleOnUp = false;
    int dropTrack = 0, dropLane = 0;              // the outline of what is being dragged in (dropLength 0: none)
    double dropBeat = 0.0, dropLength = 0.0;
    bool dragGroup = false, groupMoving = false;   // several highlighted clips are being dragged
    double groupGrab = 0.0, groupDelta = 0.0;
    int groupGrabTrack = 0, groupGrabLane = 0, groupDTrack = 0, groupDLane = 0;
    int collapseTrack = -1, collapseClip = -1;      // a click on one of several highlighted clips (no drag) keeps just that one   // the highlighted clip was clicked: a plain click removes the highlight
    int autoMode[maxTracks] = {};   // volume button: 0 = nothing shown, 1 = show the volume line, 2 = editable
    bool autoEdit(int t) const { return autoMode[t] == 2; }
    int autoDragTrack = -1, autoDragLane = -1, autoDragIdx = -1;
    juce::Rectangle<int> instrumentRect(int t) const { return { 10, laneTop(t) + headerRow(t, 21, 29), headerW - 104, 14 }; }
    juce::Rectangle<int> soundRect(int t) const      { return { buttonsRight() - 50, laneTop(t) + headerRow(t, 21, 29), 42, 14 }; }   // opens the sound knobs
    juce::Rectangle<int> fxRect(int t) const         { return soundRect(t); }   // where the effects popup opens (from the Sound view)
    juce::Rectangle<int> soloRect(int t) const       { return { buttonsRight() - 50, laneTop(t) + headerRow(t, 3, 6), 18, 16 }; }
    juce::Rectangle<int> muteRect(int t) const       { return { buttonsRight() - 30, laneTop(t) + headerRow(t, 3, 6), 22, 16 }; }
    // The faders lie along the bottom of their row (on low rows the track's ends left of ARP, where the name would be).
    juce::Rectangle<int> volumeRect(int t) const
    {
        return { 7, laneTop(t) + laneHeight(t) - 20, laneHeight(t) < 56 ? arpRect(t).getX() - 15 : headerW - 15, 14 };   // from the fold arrow to the M button
    }
    int buttonsRight() const { return headerW - faderColumn; }   // the header buttons end left of the fader
    static constexpr int faderColumn = 0;   // (the faders are horizontal: the buttons go to the right edge)
    void setVolumeFromX(int track, int x);   // the fader being dragged: volumeDragLane < 1 is the track's, else that lane's
    juce::Rectangle<int> laneVolumeRect(int t, int lane) const { return { 22, clipTop(t, lane) + laneHeight(t) - 20, headerW - 30, 14 }; }
    int volumeDragLane = -1;
    juce::Rectangle<int> filterRect(int t, int which) const { return { 8, laneTop(t) + headerRow(t, 40, 52) + which * 14, headerW - 16, 12 }; }
    void setFilterFromX(int t, int which, int x);
    juce::Rectangle<int> masterRect() const { return { headerW - 50, 9, 42, 10 }; }
    int filterDragTrack = -1, filterDragWhich = 0;

    // Collapsed sections are squeezed to a fixed-width block: time is "warped" there (viewStart is in warped beats).
    struct Squeezed { double s, e; };
    std::vector<Squeezed> squeezed;   // merged time ranges of the collapsed sections, in order
    double blockBeats() const { return juce::jmax(0.5, 70.0 / ppb); }   // what a squeezed range counts for (70 pixels wide)
    double warp(double b) const
    {
        double out = b;
        const double lc = blockBeats();
        for (const auto& r : squeezed)
        {
            const double len = r.e - r.s;
            if (b >= r.e) out -= len - lc;
            else { if (b > r.s) out -= (b - r.s) * (1.0 - lc / len); break; }
        }
        return out;
    }
    double unwarp(double w) const
    {
        double removed = 0.0;
        const double lc = blockBeats();
        for (const auto& r : squeezed)
        {
            const double ws = r.s - removed, we = ws + lc;
            if (w < ws) break;
            if (w <= we) return r.s + (w - ws) / lc * (r.e - r.s);
            removed += (r.e - r.s) - lc;
        }
        return w + removed;
    }
    float beatToX(double beat) const { return (float) (headerW + (warp(beat) - viewStart) * ppb); }
    double xToBeat(float x) const    { return unwarp(viewStart + (x - headerW) / ppb); }
    float wpx(double start, double len) const { return beatToX(start + len) - beatToX(start); }   // width of a time span on screen
    void refreshSqueezed();   // rebuilds the squeezed ranges when sections were collapsed / expanded; the view stays where it is
    void seekTo(float x, double grid = 1.0);
    bool nearPlayhead(int x, int y) const;
    bool draggingHead = false;
    int markerDrag = -1;            // marker flag being dragged
    double markerDragBeat = 0.0;
    juce::Rectangle<int> markerRect(int i, double beat) const;
    int markerAt(int x, int y) const;

    void beginRename(int t);
    void beginRenameClip(int t, int i);
    int renamingClipTrack = -1, renamingClip = -1;
    void commitRename();

    const Song& song;
    Sequencer& sequencer;
    double viewStart = 0.0;
    int middleClipT = -1, middleClipI = -1;   // the clip under the mouse when the middle button went down (a click without moving acts on it)
    // Sections: a border around the area, a small name tab at its bottom left.
    juce::Rectangle<float> sectionRect(const Section& sc) const
    {
        const int t0 = juce::jlimit(0, numTracks() - 1, sc.firstTrack), t1 = juce::jlimit(0, numTracks() - 1, sc.lastTrack);
        const float x0 = beatToX(sc.start), x1 = beatToX(sc.end);
        return { x0, (float) laneTop(t0), x1 - x0, (float) (laneTop(t1) + blockH(t1) - laneTop(t0)) - 2.0f };
    }
    juce::Rectangle<int> sectionLabelRect(const Section& sc) const
    {
        const auto r = sectionRect(sc);
        return { (int) r.getX() + 3, (int) r.getBottom() - 19, 22 + 7 * (int) sc.name.size(), 16 };
    }
    bool marquee = false;                      // dragging a selection rectangle over the clips
    juce::Rectangle<int> marqueeRect;
    std::vector<std::pair<int, int>> marqueeBase;   // the clips that were highlighted before (kept with Shift)
    bool panning = false;   // middle mouse button held: drag to move around the timeline
    double panViewStart = 0.0;
    int panScrollY = 0;
    int scrollY = 0;   // pixels the tracks are scrolled up (the ruler stays where it is)
    int contentHeight() const { int h = 0; for (int i = 0; i < numTracks(); ++i) h += blockH(i); return h; }
    int bottomCover = 0;   // pixels at the bottom that a panel (piano roll, steps, mixer) slides over
    int viewportH() const { return juce::jmax(1, getHeight() - rulerH - bottomCover); }   // the part of the tracks area that can be seen
    int maxScrollY() const { return juce::jmax(0, contentHeight() + 10 - viewportH()); }
    // Vertical scrollbar on the right edge (only when the tracks do not fit).
    static constexpr int scrollBarW = 12;
    juce::Rectangle<int> scrollTrackRect() const { return { getWidth() - scrollBarW, rulerH, scrollBarW, viewportH() }; }
    juce::Rectangle<int> scrollThumbRect() const
    {
        const int maxS = maxScrollY(), viewH = viewportH();
        const int thumbH = juce::jmax(28, viewH * viewH / (viewH + juce::jmax(1, maxS)));
        const int thumbY = rulerH + (maxS > 0 ? (viewH - thumbH) * scrollY / maxS : 0);
        return { getWidth() - scrollBarW + 2, thumbY, scrollBarW - 4, thumbH };
    }
    bool draggingScroll = false;
    int scrollGrab = 0;   // where on the thumb it was grabbed
    void clampScroll() { scrollY = juce::jlimit(0, maxScrollY(), scrollY); }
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
    int ghostLane = 0;
    juce::Point<int> downPos;

    juce::TextEditor nameEditor;
    int renamingTrack = -1;
};
