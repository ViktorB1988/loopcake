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

void MainComponent::refreshRollIfShowing(int t, int clip)
{
    if (pianoRollOpen && pianoRoll.getTrack() == t && pianoRoll.getClip() == clip)
        pianoRoll.setClip(t, clip);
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
    const auto r = SongEdit::pasteClip(song, clipboardClip, armedTrack, sequencer.getPositionBeats());   // at the position line, on the active track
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
    timeline.selectedClip = r.clip;
    timeline.selectedClipTrack = r.track;
    if (pianoRollOpen)
        pianoRoll.setClip(r.track, r.clip);
    publishSong();
}
