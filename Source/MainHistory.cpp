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
}

void MainComponent::publishSong(const juce::String& coalesceKey)
{
    for (auto& tr : song.tracks)
        tidyTakes(tr);   // lanes follow the overlaps
    recordEdit(coalesceKey);
    sequencer.setSong(std::make_shared<const Song>(song));
}

void MainComponent::resetHistory()
{
    undoStack.clear();
    redoStack.clear();
    committed = song;
}

// Applies an undo/redo snapshot. Mixer settings (name, instrument, level, mute, filter) stay as they are now.
void MainComponent::restoreSnapshot(Song s)
{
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
        if (clipExists(pianoRoll.getTrack(), pianoRoll.getClip()))
            pianoRoll.setClip(pianoRoll.getTrack(), pianoRoll.getClip());
        else
            closePianoRoll();
    }

    committed = song;
    sequencer.setSong(std::make_shared<const Song>(song));
    bpmSlider.setValue(song.bpm, juce::dontSendNotification);
    armedTrack = juce::jlimit(0, (int) song.tracks.size() - 1, armedTrack);
    syncEngines();
    fxPanel.repaint();
    lastEditKey = {};
    dirty = true;
}

void MainComponent::undo()
{
    if (tracksLocked() || undoStack.empty())
        return;
    redoStack.push_back(song);
    auto previous = std::move(undoStack.back());
    undoStack.pop_back();
    restoreSnapshot(std::move(previous));
}

void MainComponent::redo()
{
    if (tracksLocked() || redoStack.empty())
        return;
    undoStack.push_back(song);
    auto next = std::move(redoStack.back());
    redoStack.pop_back();
    restoreSnapshot(std::move(next));
}
