// Undo / redo and publishing song edits to the audio engine
#include "MainComponent.h"
#include "MainCommon.h"

void MainComponent::recordEdit(const juce::String& coalesceKey)
{
    // Every edit is an undo step: remember the state before it. Edits that arrive as a stream
    // (dragging a slider) share a key and are merged into a single step.
    const auto now = juce::Time::getMillisecondCounter();
    const bool merge = coalesceKey.isNotEmpty() && coalesceKey == lastEditKey && now - lastEditMs < 800 && !undoStack.empty();
    if (!merge)
    {
        undoStack.push_back(committed);
        if (undoStack.size() > 100)
            undoStack.erase(undoStack.begin());
        redoStack.clear();
    }
    lastEditKey = coalesceKey;
    lastEditMs = now;
    committed = song;
    dirty = true;
    ++editSerial;
    noteCloudEdit();
}

void MainComponent::clearClipSolo()
{
    if (clipSolo.first < 0)
        return;
    clipSolo = { -1, -1 };
    sequencer.setSolo({});
    timeline.clipSolo = clipSolo;
    timeline.repaint();
}

void MainComponent::refreshAutoColours()
{
    // Neighbouring tracks alternate between warm and cool colours so they are easy to tell apart.
    static const int order[Palette::numSwatches] = { 0, 6, 3, 4, 2, 7, 1, 5,      // Cherry, Periwinkle, Apricot, Orchid, Peach, Ice, Rose, Wisteria
                                                      8, 12, 10, 13, 11, 9, 14, 15 };   // Mint, Coral, Lime, Fuchsia, Lemon, Lagoon, Mocha, Olive
    // Every track gets a slot once (the least used one, the lowest first) and keeps it: deleting or moving tracks never recolours the others.
    if (colourPerTrack)
    {
        // A slot shared by two tracks (projects made when there were fewer colours) is given up while others are still free.
        bool taken[Palette::numSwatches] = {};
        int distinct = 0;
        for (const auto& tr : song.tracks)
            if (tr.autoSlot >= 0 && !taken[tr.autoSlot % Palette::numSwatches])
            {
                taken[tr.autoSlot % Palette::numSwatches] = true;
                ++distinct;
            }
        int spare = Palette::numSwatches - distinct;
        bool seen[Palette::numSwatches] = {};
        for (auto& tr : song.tracks)
            if (tr.autoSlot >= 0)
            {
                if (seen[tr.autoSlot % Palette::numSwatches] && spare > 0)
                {
                    tr.autoSlot = -1;
                    --spare;
                }
                else
                    seen[tr.autoSlot % Palette::numSwatches] = true;
            }
        for (auto& tr : song.tracks)
            if (tr.autoSlot < 0)
            {
                int uses[Palette::numSwatches] = {};
                for (const auto& other : song.tracks)
                    if (other.autoSlot >= 0)
                        ++uses[other.autoSlot];
                int best = 0;
                for (int k = 1; k < Palette::numSwatches; ++k)
                    if (uses[k] < uses[best])
                        best = k;
                tr.autoSlot = best;
            }
    }
    for (auto& tr : song.tracks)
        tr.autoColour = colourPerTrack && tr.autoSlot >= 0 ? order[tr.autoSlot % Palette::numSwatches] : -1;
    timeline.vividClips = colourPerTrack;
}

void MainComponent::publishSong(const juce::String& coalesceKey, bool keepVoices)
{
    clearClipSolo();   // clip numbers may change with an edit
    refreshAutoColours();
    for (auto& tr : song.tracks)
        tidyTakes(tr);   // lanes follow the overlaps
    recordEdit(coalesceKey);
    sequencer.setSong(playbackSong(), keepVoices);
    picker.reapplyAudition();   // (the song just sent replaced a favourite being tried out)
    dock.reapplyAudition();
}

void MainComponent::resetHistory()
{
    undoStack.clear();
    redoStack.clear();
    committed = song;
}

// Applies an undo/redo snapshot: the whole song, mixer settings (name, instrument, level, mute, filter) included.
// Loaded plugins stay as they are, except on the track of a "Paste sound" that is being undone or redone.
void MainComponent::restoreSnapshot(Song s)
{
    endInstrumentTrial();   // (undo / redo: the track may be another one afterwards)
    if (s.pasteSerial != song.pasteSerial)
        releaseTrackPlugins(s.pasteSerial > song.pasteSerial ? s.pasteTrack : song.pasteTrack);

    // A followed clip or lane in the Sound view is known by number: it stays only while that still means the same.
    if (const int shown = shownSoundTrack(); soundTrack >= 0 || soundLane >= 0)
        if (s.tracks.size() != song.tracks.size() || shown >= (int) s.tracks.size() || s.tracks[(size_t) shown].name != song.tracks[(size_t) shown].name
            || s.tracks[(size_t) shown].instrument != song.tracks[(size_t) shown].instrument
            || laneCountOf(s.tracks[(size_t) shown]) != laneCountOf(song.tracks[(size_t) shown]))
            unfollowSound();
    song = std::move(s);

    // Keep the selection and the open piano roll if their clip still exists after the undo.
    auto clipExists = [this](int t, int i)
    {
        return t >= 0 && t < (int) song.tracks.size() && i >= 0 && i < (int) song.tracks[(size_t) t].clips.size();
    };
    if (!clipExists(timeline.selectedClipTrack, timeline.selectedClip))
    {
        timeline.selectedClip = -1;
        timeline.extraSel.clear();
        timeline.selectedClipTrack = juce::jlimit(0, (int) song.tracks.size() - 1, timeline.selectedClipTrack);
    }
    if (pianoRollOpen)
    {
        if (clipExists(pianoRoll.getTrack(), pianoRoll.getClip())
            || (pianoRoll.getClip() < 0 && pianoRoll.getTrack() < (int) song.tracks.size()))   // (the empty grid stays)
            pianoRoll.reload();
        else
            closePianoRoll();
    }

    committed = song;
    sequencer.setSong(playbackSong());
    bpmSlider.setValue(song.bpm, juce::dontSendNotification);
    armedTrack = juce::jlimit(0, (int) song.tracks.size() - 1, armedTrack);
    syncEngines();
    fxPanel.repaint();
    lastEditKey = {};
    lastEditMs = juce::Time::getMillisecondCounter();   // undo and redo are edits too: backed up and auto-saved
    ++editSerial;
    noteCloudEdit();
    dirty = true;
}

void MainComponent::undo()
{
    if (tracksLocked() || undoStack.empty())
        return;
    if (undoStack.back().pasteSerial != song.pasteSerial)
        captureVstStates();   // across a "Paste sound": keep the presets as they are now, for the way back
    redoStack.push_back(song);
    auto previous = std::move(undoStack.back());
    undoStack.pop_back();
    restoreSnapshot(std::move(previous));
}

void MainComponent::redo()
{
    if (tracksLocked() || redoStack.empty())
        return;
    if (redoStack.back().pasteSerial != song.pasteSerial)
        captureVstStates();   // across a "Paste sound": keep the presets as they are now, for the way back
    undoStack.push_back(song);
    auto next = std::move(redoStack.back());
    redoStack.pop_back();
    restoreSnapshot(std::move(next));
}
