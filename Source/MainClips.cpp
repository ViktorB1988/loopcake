// Clip editing commands: move, trim, loop, copy / cut / paste, duplicate, split, delete (the song logic lives in SongEdit.h)
#include "MainComponent.h"
#include "MainCommon.h"
#include "../engine/SongEdit.h"

void MainComponent::deleteSelectedClip()
{
    const auto sel = timeline.allSelected();
    if (tracksLocked() || sel.empty())
        return;
    if (pianoRollOpen)
    {
        // The roll shows a clip that is about to go away (only when something is really deleted).
        for (const auto& p : sel)
            if (SongEdit::validClip(song, p.first, p.second)) { closePianoRoll(); break; }
    }
    const bool any = SongEdit::deleteClips(song, sel);
    timeline.selectedClip = -1;
    timeline.extraSel.clear();
    if (any)
        publishSong();
}

void MainComponent::combineSelectedClips()
{
    const auto sel = timeline.allSelected();
    if (tracksLocked() || !SongEdit::canCombine(song, sel))
        return;
    const auto r = SongEdit::combineClips(song, sel);
    if (!r)
        return;
    timeline.extraSel.clear();
    timeline.selectedClipTrack = r.track;
    timeline.selectedClip = r.clip;
    publishSong();
    if (pianoRollOpen)
        pianoRoll.setClip(r.track, r.clip);
}

void MainComponent::showClipMenu()
{
    const auto sel = timeline.allSelected();
    if (sel.empty())
        return;
    juce::PopupMenu m;
    m.addItem(191, "Combine into one clip", SongEdit::canCombine(song, sel));
    m.addSeparator();
    m.addItem(12, "Edit notes");
    m.addItem(13, "Duplicate");
    m.addItem(14, "Split at playhead");
    m.addItem(19, "Loop clip", true, sel.size() == 1 && SongEdit::validClip(song, sel[0].first, sel[0].second) && song.tracks[(size_t) sel[0].first].clips[(size_t) sel[0].second].patternLength > 0.0);
    m.addSeparator();
    m.addItem(17, "Copy");
    m.addItem(16, "Cut");
    m.addItem(18, "Paste at position line", haveClipboardClip);
    m.addSeparator();
    m.addItem(190, "Keep only this take (delete the other takes)", hasOtherTakes());
    m.addItem(15, "Delete");
    m.showMenuAsync(juce::PopupMenu::Options(), [this](int id)
    {
        if (id != 0)
            appMenu.menuItemSelected(id, 0);
    });
}

void MainComponent::refreshRollIfShowing(int t, int clip)
{
    if (pianoRollOpen && pianoRoll.getTrack() == t && pianoRoll.getClip() == clip)
        pianoRoll.reload();
}

void MainComponent::moveClip(int from, int clip, int to, double newStart, int lane)
{
    if (tracksLocked())
        return;
    const auto r = SongEdit::moveClip(song, from, clip, to, newStart, lane);
    if (!r)
        return;
    timeline.extraSel.clear();   // clip numbers shift
    timeline.selectedClipTrack = r.track;
    timeline.selectedClip = r.clip;
    if (pianoRollOpen)
        pianoRoll.setClip(r.track, r.clip);
    publishSong();
    setArmedTrack(r.track);
}

void MainComponent::trimClip(int t, int i, double newStart, double newEnd)
{
    if (tracksLocked() || !SongEdit::trimClip(song, t, i, newStart, newEnd))
        return;
    refreshRollIfShowing(t, i);
    publishSong();
}

void MainComponent::toggleLoopSelectedClip()
{
    const int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (tracksLocked() || !SongEdit::toggleLoop(song, t, i))
        return;
    refreshRollIfShowing(t, i);
    publishSong();
}

void MainComponent::copySelectedClip()
{
    const int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (!SongEdit::validClip(song, t, i))
        return;
    clipboardClip = song.tracks[(size_t) t].clips[(size_t) i];
    clipboardTrack = t;
    clipboardGroup.clear();
    if (const auto sel = timeline.allSelected(); sel.size() > 1)   // several highlighted clips are copied together
        for (const auto& p : sel)
            if (SongEdit::validClip(song, p.first, p.second))
                clipboardGroup.emplace_back(p.first, song.tracks[(size_t) p.first].clips[(size_t) p.second]);
    haveClipboardClip = true;
}

void MainComponent::cutSelectedClip()
{
    copySelectedClip();
    if (haveClipboardClip)
        deleteSelectedClip();
}

void MainComponent::pasteClip()
{
    if (tracksLocked() || !haveClipboardClip)
        return;
    if (clipboardGroup.size() > 1)
    {
        // Several clips: they keep their distances, tracks and lanes; they land at the position line, or right behind clips in the way.
        const auto placed = SongEdit::pasteClips(song, clipboardGroup, sequencer.getPositionBeats());
        if (placed.empty())
            return;
        publishSong();   // (lane tidying keeps the clip numbers)
        timeline.selectedClipTrack = placed.front().first;
        timeline.selectedClip = placed.front().second;
        timeline.extraSel.assign(placed.begin() + 1, placed.end());
        timeline.repaint();
        return;
    }
    const auto r = SongEdit::pasteClip(song, clipboardClip, armedTrack, sequencer.getPositionBeats(),
                                     armedTrack == clipboardTrack ? clipboardClip.lane : 0);   // at the position line, on the active track (same lane as the copy)
    if (!r)
        return;
    timeline.selectedClipTrack = r.track;
    timeline.selectedClip = r.clip;
    publishSong();
}

void MainComponent::duplicateSelectedClip()
{
    if (tracksLocked())
        return;
    const auto r = SongEdit::duplicateClip(song, timeline.selectedClipTrack, timeline.selectedClip);
    if (!r)
        return;
    timeline.selectedClip = r.clip;
    if (pianoRollOpen)
        pianoRoll.setClip(r.track, r.clip);
    publishSong();
}

// Splits the selected clip at the playhead (rounded to a quarter beat). Notes that cross the cut
// are cut in two.
void MainComponent::splitSelectedClip()
{
    int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (tracksLocked() || !SongEdit::validTrack(song, t))
        return;
    const double head = sequencer.getPositionBeats();
    if (!SongEdit::validClip(song, t, i))
    {
        // Nothing highlighted: split the clip of the active track that is under the position line.
        t = armedTrack;
        i = SongEdit::clipAt(song, t, head);
        if (i < 0)
            return;
        timeline.selectedClipTrack = t;
    }
    const auto r = SongEdit::splitClip(song, t, i, head);
    if (!r)
        return;
    timeline.extraSel.clear();
    timeline.selectedClip = -1;   // after a split nothing is highlighted
    timeline.selectedClipTrack = r.track;
    if (pianoRollOpen)
        pianoRoll.setClip(r.track, r.clip);   // the roll keeps showing the first half (clip numbers shift)
    publishSong();
}

// ---- Loop and takes -------------------------------------------------------------------------------------------

// What the Loop button repeats: the highlighted clips, else the whole song (rounded up to whole bars; an empty song: 4 bars).
bool MainComponent::loopRange(double& lo, double& hi) const
{
    const double bar = song.barBeats();
    if (!lastSolo.empty())
    {
        lo = 1.0e18;
        hi = -1.0;
        for (const auto& p : lastSolo)
        {
            if (!SongEdit::validClip(song, p.first, p.second))
                continue;
            const auto& c = song.tracks[(size_t) p.first].clips[(size_t) p.second];
            lo = juce::jmin(lo, c.start);
            hi = juce::jmax(hi, c.start + c.length);
        }
        return hi > lo + 0.25;
    }
    double end = playbackEnd();
    if (end <= 0.0)
        end = 4.0 * bar;
    lo = 0.0;
    hi = std::ceil(end / bar - 1.0e-9) * bar;
    return hi > lo + 0.25;
}

void MainComponent::updateLoop()
{
    if (sequencer.isRecording() && recLooping)
    {
        loopActive = true;
        sequencer.setLoop(true, recLoopLo, recLoopHi);   // fixed while recording
        return;
    }
    double lo = 0.0, hi = 0.0;
    loopActive = loopEnabled && loopRange(lo, hi);
    sequencer.setLoop(loopActive, lo, hi);
    if (loopActive && sequencer.isPlaying() && !sequencer.isRecording())
    {
        const double pos = sequencer.getPositionBeats();
        if (pos >= hi + 1.0e-6)
            sequencer.setPositionBeats(lo);   // the loop changed under the play bar: back into it
    }
}

void MainComponent::toggleLoop()
{
    loopEnabled = !loopEnabled;
    loopButton.setToggleState(loopEnabled, juce::dontSendNotification);
    updateLoop();
}

// Takes are clips of one track that lie on top of each other (every recording or loop pass gets its own lane).
static bool overlapsClip(const Clip& a, const Clip& b)
{
    return a.start < b.start + b.length - 1.0e-6 && b.start < a.start + a.length - 1.0e-6;
}

bool MainComponent::hasOtherTakes() const
{
    const int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (!SongEdit::validClip(song, t, i))
        return false;
    const auto& clips = song.tracks[(size_t) t].clips;
    for (int j = 0; j < (int) clips.size(); ++j)
        if (j != i && overlapsClip(clips[(size_t) i], clips[(size_t) j]))
            return true;
    return false;
}

// "This is the take I want": deletes the other clips of the track that overlap the highlighted one (undo brings them back).
void MainComponent::keepOnlySelectedTake()
{
    const int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (tracksLocked() || !hasOtherTakes())
        return;
    const auto& clips = song.tracks[(size_t) t].clips;
    std::vector<std::pair<int, int>> others;
    int below = 0;
    for (int j = 0; j < (int) clips.size(); ++j)
        if (j != i && overlapsClip(clips[(size_t) i], clips[(size_t) j]))
        {
            others.emplace_back(t, j);
            if (j < i) ++below;
        }
    if (pianoRollOpen)
        closePianoRoll();
    if (SongEdit::deleteClips(song, others))
    {
        timeline.selectedClip = i - below;   // the kept take keeps its highlight
        timeline.extraSel.clear();
        publishSong();
    }
}
