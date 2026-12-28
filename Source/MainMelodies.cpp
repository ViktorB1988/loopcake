#include "MainComponent.h"
#include "../engine/SongEdit.h"

// "Melodies for inspiration": clips kept for all projects, and the panel that lists them.

void MainComponent::showMelodies(bool open)
{
    melodiesOpen = open;
    stopMelodyPreview();   // (the list is read anew, or goes away)
    if (open)
        reloadMelodies();
    if (open)
        syncMelodiesSoon();
    timeline.clearDropPreview();
    resized();
    repaint();
}

void MainComponent::reloadMelodies()
{
    std::vector<Melody> list;
    if (! Melodies::load(list))
        return sayStatus("The melodies file cannot be read");
    for (auto& m : list)
        for (const auto& old : melodies)
            if (old.id == m.id)
                m.from = old.from;
    stopMelodyPreview();
    melodies = std::move(list);
}

int MainComponent::melodyIndex(const juce::String& id) const
{
    for (int i = 0; i < (int) melodies.size(); ++i)
        if (melodies[(size_t) i].id == id)
            return i;
    return -1;
}

bool MainComponent::saveMelodies(const juce::StringArray& removed, const juce::StringArray& rewritten)
{
    stopMelodyPreview();   // (the cards may have changed places)
    const bool saved = Melodies::save(melodies, removed, rewritten);
    if (! saved)
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Melodies for inspiration",
                                               "The melodies could not be saved.");
    else
        syncMelodiesSoon(2000);   // (a few changes in a row go up together)
    reloadMelodies();
    melodyPanel.refresh(melodiesRight, song.barBeats());
    return saved;
}

void MainComponent::addSelectionToMelodies(bool asBeats)
{
    const auto sel = timeline.allSelected();
    std::vector<Melody> kept;
    if (! Melodies::load(kept))
        return sayStatus("The melodies file cannot be read: nothing was added");
    captureVstStates();   // so a plugin's preset travels along
    int added = 0;
    for (const auto& [t, i] : sel)
    {
        if (! SongEdit::validClip(song, t, i) || (asBeats && song.tracks[(size_t) t].instrument != Instrument::drums))
            continue;
        Melody m;
        m.beat = asBeats;
        m.sound = song.tracks[(size_t) t];
        Clip clip = m.sound.clips[(size_t) i];
        clip.start = 0.0;
        clip.lane = 0;
        clip.fresh = false;
        m.sound.clips = { clip };
        m.sound.volumeAuto.clear();
        m.sound.laneAuto.clear();
        m.sound.autoSlot = -1;
        m.name = clip.name.empty() ? juce::String(instrumentLabel(m.sound.instrument)) + " " + juce::String((int) kept.size() + 1)
                                   : juce::String(clip.name);
        kept.insert(kept.begin(), std::move(m));   // the newest first
        ++added;
    }
    if (added == 0)
        return;
    melodies = std::move(kept);
    if (! saveMelodies())
        return;
    melodyPanel.showKind(asBeats);
    showMelodies(true);
    const juce::String where = asBeats ? " to Beats for inspiration" : " to Melodies for inspiration";
    sayStatus(added == 1 ? "Clip added" + where : juce::String(added) + " clips added" + where);
}

void MainComponent::stopMelodyPreview()
{
    melodyPreview.stop();
    melodyPanel.setPlaying(-1);
}

void MainComponent::previewMelody(int index)
{
    if (index < 0 || index >= (int) melodies.size())
        return;
    if (melodyPanel.getPlaying() == index)
        return stopMelodyPreview();
    playMelody(index);
}

void MainComponent::playMelody(int index)
{
    if (index < 0 || index >= (int) melodies.size())
        return;
    stopMelodyPreview();
    const auto& m = melodies[(size_t) index];
    if (m.sound.instrument == Instrument::vst)
        return sayStatus("Plugin instruments cannot be played here: add the melody to a track to hear it");
    auto one = std::make_shared<Song>();
    one->bpm = song.bpm;
    one->timeSigNum = song.timeSigNum;
    one->timeSigDen = song.timeSigDen;
    one->masterVolume = song.masterVolume;
    one->tracks = { m.sound };
    one->tracks.front().mute = false;
    one->tracks.front().clips.front().muted = false;
    melodyPreview.start(one, m.from);
    melodyPanel.setPlaying(index);
}

// track == number of tracks: a new one, with the melody's own instrument and sound.
void MainComponent::addMelody(int index, int track, int lane, double beat)
{
    if (tracksLocked())
        return sayStatus("Can't add while recording or exporting");
    if (index < 0 || index >= (int) melodies.size())
        return;
    const auto& m = melodies[(size_t) index];
    if (placeClip(m.sound, m.clip(), track, lane, beat))
        sayStatus("\"" + m.name + "\" added");
}

// Puts a clip on `track`; track == number of tracks: on a new one that sounds as `sound`.
bool MainComponent::placeClip(const Track& sound, Clip clip, int track, int lane, double beat)
{
    std::pair<int, int> placed;
    if (SongEdit::validTrack(song, track))
    {
        const auto r = SongEdit::pasteClip(song, clip, track, beat, lane);
        if (! r)
            return false;
        publishSong();
        placed = { r.track, r.clip };
    }
    else
    {
        const int n = (int) song.tracks.size();
        if (n >= maxTracks)
        {
            sayStatus("No room for another track");
            return false;
        }
        std::vector<Track> sources((size_t) n + 1);
        sources.back() = sound;
        clip.start = juce::jmax(0.0, beat);
        const auto made = SongEdit::pasteFromProject(song, { { n, clip } }, sources);
        if (made.empty())
            return false;
        publishSong();
        syncEngines();   // (the new track needs its instrument)
        placed = made.front();
    }
    setArmedTrack(placed.first);
    timeline.extraSel.clear();
    timeline.selectedClipTrack = placed.first;
    timeline.selectedClip = placed.second;
    timeline.ensureTrackVisible(placed.first);
    timeline.showBeat(song.tracks[(size_t) placed.first].clips[(size_t) placed.second].start);
    timeline.repaint();
    return true;
}

void MainComponent::renameMelody(int index)
{
    if (index < 0 || index >= (int) melodies.size())
        return;
    auto* w = new juce::AlertWindow("Rename melody", "Name:", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor("name", melodies[(size_t) index].name);
    w->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<MainComponent>(this), w, id = melodies[(size_t) index].id](int result)
    {
        const auto name = w->getTextEditorContents("name").trim();
        if (result != 1 || safe == nullptr || name.isEmpty())
            return;
        if (const int i = safe->melodyIndex(id); i >= 0)
        {
            safe->melodies[(size_t) i].name = name;
            safe->saveMelodies();
        }
    }), true);
}

void MainComponent::setMelodyCategory(int index, const juce::String& category)
{
    if (index < 0 || index >= (int) melodies.size())
        return;
    melodies[(size_t) index].category = category;
    saveMelodies();
}

void MainComponent::askMelodyCategory(int index)
{
    if (index < 0 || index >= (int) melodies.size())
        return;
    auto* w = new juce::AlertWindow("New category", "Name of the category:", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor("name", {});
    w->addButton("Create", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<MainComponent>(this), w, id = melodies[(size_t) index].id](int result)
    {
        const auto name = w->getTextEditorContents("name").trim();
        if (result == 1 && safe != nullptr && name.isNotEmpty())
            safe->setMelodyCategory(safe->melodyIndex(id), name);
    }), true);
}

void MainComponent::openMelodyRecorder()
{
    if (beatOpen.load())
        return;
    if (tracksLocked())
        return sayStatus("Can't open the recorder while recording or exporting");
    if (sequencer.isPlaying())
        togglePlay();
    stopMelodyPreview();
    endInstrumentTrial();
    // It starts with the sound of the active track.
    Track sound;
    captureVstStates();   // so a plugin's preset travels along
    if (SongEdit::validTrack(song, armedTrack))
        sound = song.tracks[(size_t) armedTrack];
    showMelodyRecorder(std::move(sound), armedTrack);
}

void MainComponent::editMelody(int index)
{
    if (tracksLocked())
        return sayStatus("Can't open the recorder while recording or exporting");
    if (index < 0 || index >= (int) melodies.size())
        return;
    if (sequencer.isPlaying())
        togglePlay();
    stopMelodyPreview();
    endInstrumentTrial();
    const Track saved = melodies[(size_t) index].sound;
    recorderEditId = melodies[(size_t) index].id;
    showMelodyRecorder(saved);
    melodyRecorder.load(saved);
    recorderPanel.refresh();
}

// A plugin's place is taken by the synth.
void MainComponent::showMelodyRecorder(Track sound, int pluginTrack)
{
    sound.clips.clear();
    sound.volumeAuto.clear();
    sound.laneAuto.clear();
    sound.mute = false;
    sound.autoSlot = -1;
    const bool hasPlugin = sound.instrument == Instrument::vst && pluginTrack >= 0 && pluginTrack < maxTracks
                           && sequencer.getInstrumentPlugin(pluginTrack) != nullptr;
    sequencer.lentTrack = hasPlugin ? pluginTrack : -1;
    if (sound.instrument == Instrument::vst && ! hasPlugin)
    {
        sound.instrument = Instrument::synth;
        sayStatus("Plugin instruments are not available in the recorder");
    }
    melodyRecorder.open(sound, song.bpm, song.timeSigNum, song.timeSigDen, sequencer.getClickStep());
    sequencer.requestRelease();   // (keys still down on the track are let go)
    sequencer.divertTo = &melodyRecorder.input;
    recorderOpen = true;
    recorderPanel.setBars(song.timeSigNum, song.timeSigDen);
    recorderPanel.setInstruments(builtInInstruments());
    if (! recorderPanel.isVisible())
    {
        float scale = 1.0f;
        if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds()))
            scale = (float) display->scale;
        recorderPanel.setBehind(createComponentSnapshot(getLocalBounds(), true, scale));
    }
    recorderPanel.setVisible(true);
    recorderPanel.toFront(false);
    recorderPanel.opened();
    grabKeyboardFocus();
}

void MainComponent::closeMelodyRecorder(bool keepQuestion)
{
    if (! recorderOpen.load())
        return;
    if (keepQuestion && (melodyRecorder.changed() || melodyRecorder.isRecording()))
    {
        melodyRecorder.stop();
        recorderPanel.refresh();
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Record a melody",
            melodyRecorder.isEditing() ? "Close without saving? The changes will be lost." : "Close without saving? The recording will be lost.",
            "Discard", "Keep", this,
            juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<MainComponent>(this)](int result)
            {
                if (result == 1 && safe != nullptr)
                    safe->closeMelodyRecorder(false);
            }));
        return;
    }
    sequencer.divertTo = nullptr;
    recorderOpen = false;
    melodyRecorder.close();
    if (sequencer.lentTrack.exchange(-1) >= 0)
        sequencer.requestRelease();   // (the plugin goes back without hanging notes)
    recorderPanel.closed();
    recorderPanel.setVisible(false);
    recorderPanel.setBehind({});
    grabKeyboardFocus();
}

void MainComponent::recorderRecord(bool append)
{
    recorderPanel.endDrag();
    if (melodyRecorder.isRecording())
    {
        static const double grids[] = { 1.0, 0.5, 0.25, 0.125 };
        melodyRecorder.stop(quantizeRec ? grids[quantizeIndex] : 0.0);
    }
    else
    {
        recorderPanel.setBar(0.0);
        melodyRecorder.record(append);
    }
    recorderPanel.refresh();
}

void MainComponent::recorderPlay()
{
    if (melodyRecorder.isRecording())
        return recorderRecord();
    if (melodyRecorder.isPlaying())
    {
        recorderPanel.setBar(melodyRecorder.position());   // (the bar stays where it stopped)
        melodyRecorder.stop();
    }
    else
        melodyRecorder.play(recorderPanel.barAt());
    recorderPanel.refresh();
}

void MainComponent::saveRecordedMelody()
{
    if (! melodyRecorder.hasTake() || melodyRecorder.isRecording())
        return;
    std::vector<Melody> kept;
    if (! Melodies::load(kept))
        return sayStatus("The melodies file cannot be read: the recording was not saved");
    if (const int t = sequencer.lentTrack.load(); SongEdit::validTrack(song, t))
    {
        captureVstStates();   // (the plugin may have been adjusted since the recorder opened)
        melodyRecorder.setPluginState(song.tracks[(size_t) t].vstState);
    }
    const bool editing = melodyRecorder.isEditing();
    Melody* edited = nullptr;
    for (auto& old : kept)
        if (editing && old.id == recorderEditId)
            edited = &old;
    juce::StringArray rewritten;
    if (edited != nullptr)
    {
        edited->sound = melodyRecorder.withClip();
        rewritten.add(edited->id);
    }
    else   // new, or removed meanwhile
    {
        Melody m;
        m.sound = melodyRecorder.withClip();
        m.name = juce::String(instrumentLabel(m.sound.instrument)) + " " + juce::String((int) kept.size() + 1);
        kept.insert(kept.begin(), std::move(m));
    }
    melodies = std::move(kept);
    if (! saveMelodies({}, rewritten))
        return;   // (the recorder stays: the take is not lost)
    closeMelodyRecorder(false);
    sayStatus(editing ? "Melody saved" : "Recording saved to Melodies for inspiration");
}

void MainComponent::chooseRecorderInstrument(int id)
{
    if (! recorderOpen.load() || melodyRecorder.isRecording())
        return;
    Track sound;   // that instrument as it comes, without the old one's settings
    sound.instrument = (Instrument) id;
    startingTone(sound.instrument, sound.cutoff, sound.resonance);
    melodyRecorder.setSound(sound);
    recorderPanel.refresh();
}

void MainComponent::deleteMelody(int index)
{
    if (index < 0 || index >= (int) melodies.size())
        return;
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Delete melody",
        "Delete \"" + melodies[(size_t) index].name + "\" from your melodies? This cannot be undone.", "Delete", "Cancel", this,
        juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<MainComponent>(this), id = melodies[(size_t) index].id](int result)
    {
        if (result != 1 || safe == nullptr)
            return;
        if (const int i = safe->melodyIndex(id); i >= 0)
        {
            safe->melodies.erase(safe->melodies.begin() + i);
            safe->saveMelodies({ id });
        }
    }));
}
