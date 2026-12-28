#include "MainComponent.h"
#include "Palette.h"
#include "MainCommon.h"
#include "ArpPanel.h"
#include "EnvPanel.h"
#include "ToneBox.h"
#include "../engine/SongEdit.h"

MainComponent::MainComponent()
{
    setSize(1000, 680);
    setWantsKeyboardFocus(true);
    addMouseListener(this, true);   // so clicks on children also give this view keyboard focus

    sequencer.setSong(std::make_shared<const Song>(song));
    {
        // Reuse the device chosen last time (saved by saveAudioState); fall back to the system default.
        std::unique_ptr<juce::XmlElement> saved;
        const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/audio.xml");
        if (file.existsAsFile())
            saved = juce::XmlDocument::parse(file);
        const auto error = deviceManager.initialise(0, 2, saved.get(), true);
        if (error.isNotEmpty() && saved != nullptr)
            deviceManager.initialiseWithDefaultDevices(0, 2);
    }
    deviceManager.addChangeListener(&audioSaver);
    loadMidiSettings();
    loadMidiMap();
    player.setSource(&sequencer);
    deviceManager.addAudioCallback(&player);
    previewPlayer.setSource(&melodyPreview);
    deviceManager.addAudioCallback(&previewPlayer);
    melodyRecorder.plugin = [this](engine::AudioView& audio, const std::vector<engine::MidiEvent>& events, bool allOff)
    {
        sequencer.renderLent(audio, events, allOff);
    };
    recorderPlayer.setSource(&melodyRecorder);
    deviceManager.addAudioCallback(&recorderPlayer);
    beatPlayer.setSource(&beatMaker);
    deviceManager.addAudioCallback(&beatPlayer);

    // A saved device (typically ASIO4ALL with nothing enabled in its panel) can fail to start:
    // fall back to the normal Windows audio so the app is usable, instead of staying silent.
    if (auto* dev = deviceManager.getCurrentAudioDevice(); dev == nullptr || !dev->isPlaying())
    {
        deviceManager.removeAudioCallback(&player);
        deviceManager.closeAudioDevice();
        deviceManager.setCurrentAudioDeviceType("Windows Audio", true);
        deviceManager.initialiseWithDefaultDevices(0, 2);
        deviceManager.addAudioCallback(&player);
    }

    playButton.setComponentID("play");
    recButton.setComponentID("rec");
    clickButton.setComponentID("metronome");   // drawn as an icon
    for (auto* b : { &playButton, &recButton, &clickButton, &loopButton, &quantizeButton, &followLineButton, &followClipButton })
    {
        b->setLookAndFeel(&flatLook);
        b->setWantsKeyboardFocus(false);
        b->setMouseClickGrabsKeyboardFocus(false);
        addAndMakeVisible(b);
    }
    playButton.onClick  = [this] { togglePlay(); };
    recButton.onClick   = [this] { if (recLongFired) { recLongFired = false; return; } toggleRecord(); };
    clickButton.onClick = [this] { sequencer.setMetronome(!sequencer.isMetronomeOn()); };
    quantizeButton.onClick = [this] { quantizeRec = !quantizeRec; updateQuantizeButton(); };
    loopButton.onClick = [this] { toggleLoop(); };
    keyButton.setLookAndFeel(&flatLook);
    keyButton.setWantsKeyboardFocus(false);
    keyButton.setMouseClickGrabsKeyboardFocus(false);
    keyButton.setTooltip("Key lock: notes you play are moved into the chosen key");
    keyButton.onClick = [this] { showKeyLockMenu(); };
    addAndMakeVisible(keyButton);
    for (auto& h : keyHeld) h = -1;
    mixerButton.setLookAndFeel(&flatLook);
    mixerButton.setWantsKeyboardFocus(false);
    mixerButton.setMouseClickGrabsKeyboardFocus(false);
    mixerButton.setTooltip("Mixer: volume, pan, mute and solo of all tracks  [X]");
    mixerButton.onClick = [this] { toggleMixer(); };

    timeSigButton.setLookAndFeel(&flatLook);
    timeSigButton.setWantsKeyboardFocus(false);
    timeSigButton.setMouseClickGrabsKeyboardFocus(false);
    timeSigButton.setTooltip("Time signature (rhythm): 4/4, 3/4, 6/8 ...");
    timeSigButton.onClick = [this] { showTimeSigMenu(); };
    addAndMakeVisible(timeSigButton);

    chordButton.setLookAndFeel(&flatLook);
    chordButton.setWantsKeyboardFocus(false);
    chordButton.setMouseClickGrabsKeyboardFocus(false);
    chordButton.setTooltip("Chord mode: one key plays a chord in the key of the active track  [H]");
    chordButton.onClick = [this] { toggleChordMode(); };
    addChildComponent(chordButton);   // in the status row beside the MIDI devices, only while chord mode is on (H); a click turns it off
    quantizeButton.setTooltip("Snap recorded notes to the grid (grid: Transport menu)");
    updateQuantizeButton();
    clickButton.setTooltip("Metronome  [M, with no clip highlighted]  (speed: Transport menu)");
    loopButton.setTooltip("Loop: repeat the highlighted clip(s), or the whole song. While recording, every pass becomes its own take");
    playButton.setTooltip("Play / stop  [Space]");
    recButton.setTooltip("Record  [R]   (hold it for a moment: record without playing the other tracks)");

    auto styleSlider = [this](juce::Slider& s, juce::Slider::SliderStyle style)
    {
        s.setSliderStyle(style);
        s.setWantsKeyboardFocus(false);
        s.setMouseClickGrabsKeyboardFocus(false);
        addAndMakeVisible(s);
    };

    styleSlider(bpmSlider, juce::Slider::LinearBar);
    bpmSlider.setRange(40.0, 240.0, 1.0);
    bpmSlider.setValue(song.bpm, juce::dontSendNotification);
    bpmSlider.setTextValueSuffix(" bpm");
    bpmSlider.setComponentID("tempo");
    bpmSlider.setTooltip("Tempo: drag left / right, or use the mouse wheel");
    bpmSlider.setLookAndFeel(&flatLook);
    bpmSlider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);   // the look-and-feel draws the number itself
    bpmSlider.onValueChange = [this]
    {
        const double beat = sequencer.getPositionBeats();   // keep the playhead on the same beat
        song.bpm = bpmSlider.getValue();
        publishSong("bpm");
        sequencer.setPositionBeats(beat);
    };

    positionLabel.setFont(juce::Font(juce::FontOptions(Palette::fs(22.0f), juce::Font::bold)));
    positionLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(positionLabel);

    timeline.onSeek = [this](double beat) { seek(beat); };
    timeline.onMiddleClickClip = [this](int t, int clip)
    {
        if (!SongEdit::validClip(song, t, clip))
            return;
        if (clipSolo == std::make_pair(t, clip))
        {
            clearClipSolo();   // a second middle click on the soloed clip switches the solo off again
            return;
        }
        timeline.extraSel.clear();
        timeline.selectedClipTrack = t;
        timeline.selectedClip = clip;
        clipSolo = { t, clip };   // (set before onSelect so that it is not cleared as "another clip")
        timeline.onSelect(t, clip);
        sequencer.setSolo({ { t, clip } });
        timeline.clipSolo = clipSolo;
        seek(song.tracks[(size_t) t].clips[(size_t) clip].start);
        timeline.repaint();
    };
    timeline.onRenameSection = [this](int i) { renameSection(i); };
    timeline.onLoopSection = [this](int i) { loopSection(i); };
    timeline.onDeleteSection = [this](int i)
    {
        if (tracksLocked() || !SongEdit::deleteSection(song, i))
            return;
        publishSong();
        timeline.repaint();
    };
    timeline.onToggleSection = [this](int i)
    {
        if (i < 0 || i >= (int) song.sections.size())
            return;
        song.sections[(size_t) i].collapsed = !song.sections[(size_t) i].collapsed;
        publishSong();   // (kept in the project and in undo)
        timeline.repaint();
    };
    timeline.onDuplicateSection = [this](int i)
    {
        if (tracksLocked() || SongEdit::duplicateSection(song, i) < 0)
            return;
        publishSong();   // (the copy sits right behind the original; overlaps become take lanes)
        timeline.repaint();
    };
    timeline.onMoveSection = [this](int i, double delta)
    {
        if (tracksLocked() || !SongEdit::moveSection(song, i, delta))
            return;
        publishSong();   // (clip numbers stay; overlaps are resolved into take lanes)
        timeline.repaint();
    };
    timeline.onOpenClip = [this]
    {
        // Only a double-click on a clip moves the position line to its beginning (a single click just highlights it),
        // except while the music is playing inside that very clip.
        if (SongEdit::validClip(song, timeline.selectedClipTrack, timeline.selectedClip))
        {
            const auto& c = song.tracks[(size_t) timeline.selectedClipTrack].clips[(size_t) timeline.selectedClip];
            const double pos = sequencer.getPositionBeats();
            if (!(sequencer.isPlaying() && pos >= c.start && pos < c.start + c.length))
                seek(c.start);
        }
        openPreferredPanel();   // the panel is closed only by Esc or its X button
    };
    timeline.onSelect = [this](int t, int clip)
    {
        if (clipSolo.first >= 0 && (clipSolo.first != t || clipSolo.second != clip))
            clearClipSolo();   // another clip (or a track) was picked: the temporary solo ends
        // Remember what the roll showed before this click (a double-click is two quick selects).
        const auto now = juce::Time::getMillisecondCounter();
        if (now - lastSelectMs > 600)
        {
            clickRollTrack = pianoRollOpen ? pianoRoll.getTrack() : -1;
            clickRollClip  = pianoRollOpen ? pianoRoll.getClip()  : -1;
        }
        lastSelectMs = now;
        if (stepsOpen && clip >= 0 && (stepSeq.getTrack() != t || stepSeq.getClip() != clip))
            lastStepSig = -1;   // (also back from a clip "Follow clip" went to)
        tabs.notesEnabled = clip >= 0 || pianoRollOpen || (t >= 0 && t < (int) song.tracks.size());
        tabs.repaint();
        if (clip >= 0 && soundOpen && t >= 0 && t < (int) song.tracks.size() && clip < (int) song.tracks[(size_t) t].clips.size())
        {
            followSound(t, song.tracks[(size_t) t].clips[(size_t) clip].lane);
            soundJustOpened = true;   // this click must not close the floating view
            juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->soundJustOpened = false; });
        }
        if (clip >= 0 || timeline.deselectingClip)
        {
            // Clicking a clip highlights its track too (where recording and live notes go), except while recording.
            if (clip >= 0 && t >= 0 && t < (int) song.tracks.size() && ! tracksLocked() && ! stepRecording.load()
                && (t != armedTrack || ! trackActive))
            {
                endInstrumentTrial();
                armedTrack = t;   // (not setArmedTrack: the view must not scroll under the mouse)
                trackActive = true;
                soundTrack = -1;
                syncEngines();
                showNotesForTrack(t);   // (Notes or Steps, as this track prefers; the clip is set below)
            }
        }
        else
        {
            if (!trackActive)
            {
                trackActive = true;   // clicking a track highlights it again
                syncEngines();
            }
            setArmedTrack(t);
            if (soundOpen)
                followSound(-1, -1);
        }
        if (pianoRollOpen && clip >= 0)
        {
            const auto sel = timeline.allSelected();
            if (sel.size() > 1)
                pianoRoll.setGroup(sel, t, clip);   // several highlighted clips: all their notes are shown and edited together
            else
                pianoRoll.setClip(t, clip);
        }
        else if (pianoRollOpen && timeline.selectedClip < 0)
            showNotesForTrack(t);   // a track was selected: its notes fill the Notes area right away (a highlighted clip keeps its place there)
    };
    timeline.onToggleTrack = [this](int)
    {
        trackActive = false;   // no highlighted track: everything plays, and nothing can be recorded
        syncEngines();
    };
    timeline.onSetMute = [this](int t, bool mute)
    {
        song.tracks[(size_t) t].mute = mute;
        syncEngines();
        recordEdit();
    };
    timeline.onSetVolume = [this](int t, float volume)
    {
        if (song.tracks[(size_t) t].volume == volume)
            return;   // (no empty undo step, e.g. a double-click on a fader that is already at the starting level)
        song.tracks[(size_t) t].volume = volume;
        syncEngines();
        timeline.repaintMeters();   // the header fader follows (also when the Mixer moved it)
        recordEdit("vol" + juce::String(t));
    };
    timeline.onSetLaneVolume = [this](int t, int lane, float volume)
    {
        if (t < 0 || t >= (int) song.tracks.size() || lane < 0 || lane >= 16 || laneSettingsOf(song.tracks[(size_t) t], lane).volume == volume)
            return;
        auto& tk = song.tracks[(size_t) t];
        laneSettingsFor(tk, lane).volume = volume;
        while (!tk.laneSet.empty() && tk.laneSet.back().isDefault())
            tk.laneSet.pop_back();
        syncEngines();
        publishSong();
        timeline.repaintMeters();
        recordEdit("lanevol" + juce::String(t) + "_" + juce::String(lane));
    };
    timeline.onSetAutomation = [this](int t, int lane, std::vector<AutoPoint> pts)
    {
        auto& tr = song.tracks[(size_t) t];
        if (lane == -2)
            tr.laneAuto.clear();   // all lane lines
        else if (lane < 0)
            tr.volumeAuto = std::move(pts);
        else if (lane < 16)
        {
            if ((int) tr.laneAuto.size() <= lane)
                tr.laneAuto.resize((size_t) lane + 1);
            tr.laneAuto[(size_t) lane] = std::move(pts);
            while (!tr.laneAuto.empty() && tr.laneAuto.back().empty())
                tr.laneAuto.pop_back();
        }
        publishSong("auto" + juce::String(t) + "_" + juce::String(lane));   // the audio thread reads the line from the song
        timeline.repaint();
    };
    timeline.onOpenArp = [this](int t, juce::Rectangle<int> area)
    {
        if (t < 0 || t >= (int) song.tracks.size())
            return;
        area = getLocalArea(nullptr, area);   // callers give screen coordinates, a call-out inside this window wants its own
        auto panel = std::make_unique<ArpPanel>(song.tracks[(size_t) t].arp);
        panel->onChange = [this, t](const Arp& a)
        {
            if (t < (int) song.tracks.size())
            {
                song.tracks[(size_t) t].arp = a;
                publishSong("arp" + juce::String(t));
                timeline.repaint();
            }
        };
        juce::CallOutBox::launchAsynchronously(std::move(panel), area, this);
    };
    timeline.onOpenSound = [this](int t)
    {
        if (t < 0 || t >= (int) song.tracks.size())
            return;
        const bool sameTrack = trackActive && shownSoundTrack() == t && shownSoundLane() < 0;
        soundTrack = soundLane = -1;
        trackActive = true;
        setArmedTrack(t);
        syncEngines();
        if (soundOpen && ! soundPinned && sameTrack)
            toggleSound();
        else if (! soundOpen)
            toggleSound();
        else
            resized();   // (the popup moves to this track)
        soundPanel.refresh();
        soundJustOpened = true;
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->soundJustOpened = false; });
    };
    timeline.onMoveClips = [this](std::vector<std::pair<int, int>> sel, double delta, int dTrack, int dLane)
    {
        if (tracksLocked())
            return;
        if (pianoRollOpen && dTrack != 0)
            closePianoRoll();   // clip numbers change when clips change track
        const auto placed = SongEdit::moveClipsTo(song, sel, delta, dTrack, dLane);
        if (placed.empty())
            return;
        if (dTrack != 0)
        {
            timeline.selectedClipTrack = placed.front().first;
            timeline.selectedClip = placed.front().second;
            timeline.extraSel.assign(placed.begin() + 1, placed.end());
        }
        publishSong();   // (lane tidying keeps the clip numbers)
        if (pianoRollOpen)
            pianoRoll.reload();
    };
    timeline.onClipMenu = [this] { showClipMenu(); };
    timeline.onMoveTrack = [this](int from, int to) { moveTrack(from, to); };
    timeline.onDeleteLane = [this](int t, int lane)
    {
        if (tracksLocked())
            return;
        if (pianoRollOpen)
            closePianoRoll();   // the open clip may be on that lane
        if (!SongEdit::deleteLane(song, t, lane))
            return;
        unfollowSound();   // lane numbers shift
        if (t < maxTracks) soloedLanes[t] = 0;   // lane numbers shift
        timeline.selectedClip = -1;
        timeline.extraSel.clear();
        publishSong();
        timeline.repaint();
    };
    timeline.onAddLane = [this](int t)
    {
        if (t >= 0 && t < (int) song.tracks.size())
        {
            auto& tr = song.tracks[(size_t) t];
            tr.minLanes = laneCountOf(tr) + 1;
            recordEdit();
            timeline.repaint();
        }
    };
    timeline.onSetTrackColour = [this](int t, int colour)
    {
        if (t >= 0 && t < (int) song.tracks.size())
        {
            song.tracks[(size_t) t].colour = colour;
            recordEdit();
            timeline.repaint();
            mixer.repaint();
            dial.repaint();
        }
    };
    timeline.onSetCollapsed = [this](int t, bool collapsed)
    {
        if (t >= 0 && t < (int) song.tracks.size())
        {
            song.tracks[(size_t) t].collapsed = collapsed;
            recordEdit();   // saved with the project
            timeline.repaint();
        }
    };
    timeline.onAddTrack = [this] { addTrack(); };
    timeline.onAddMarker = [this](double beat) { addMarkerAt(beat); };
    timeline.onLoopMark = [this](double beat, int what) { setLoopMark(beat, what); };
    pianoRoll.onLoopMark = [this](double beat, int what) { setLoopMark(beat, what); };
    pianoRoll.onLoopNotes = [this](int t, int clip, std::vector<int> notes) { startNoteLoop(t, clip, notes); };
    pianoRoll.onStopNoteLoop = [this] { stopNoteLoop(); };
    pianoRoll.onClose = [this] { closePianoRoll(); };
    stepSeq.onClose = [this] { closeSteps(); };
    auto removeSpan = [this](double from, double to)
    {
        if (tracksLocked() || !SongEdit::removeRange(song, from, to))
            return;
        timeline.selectedClip = -1;   // clip numbers change
        timeline.extraSel.clear();
        clearClipSolo();
        if (pianoRollOpen)
            closePianoRoll();
        publishSong();
        timeline.repaint();
    };
    timeline.onRemoveBar = [this, removeSpan](int bar) { removeSpan(bar * song.barBeats(), (bar + 1) * song.barBeats()); };
    timeline.onRemoveBeat = [removeSpan](double beat) { removeSpan(beat, beat + 1.0); };
    timeline.onLaneMenu = [this](int t, int lane, double beat) { showLaneMenu(t, lane, beat); };
    timeline.onLoopScope = [this](int t, int lane) { toggleLoopScope(t, lane); };
    timeline.onMoveMarker = [this](int i, double beat) { moveMarker(i, beat); };
    timeline.onRenameMarker = [this](int i) { renameMarker(i); };
    timeline.onDeleteMarker = [this](int i) { deleteMarker(i); };
    timeline.onRepeatSection = [this](int i, int times) { repeatSectionOfMarker(i, times); };
    timeline.onSetFilter = [this](int t, int which, float value)
    {
        auto& tr = song.tracks[(size_t) t];
        (which == 0 ? tr.cutoff : tr.resonance) = value;
        syncEngines();
        recordEdit("filter" + juce::String(t * 10 + which));
    };
    timeline.onTrimClip = [this](int t, int clip, double s, double e) { trimClip(t, clip, s, e); };
    timeline.onSetPan = [this](int t, float pan)
    {
        song.tracks[(size_t) t].pan = pan;
        syncEngines();
        recordEdit("pan" + juce::String(t));
    };
    timeline.onDeleteTrack = [this](int t) { confirmDeleteTrack(t); };
    timeline.onTransposeTrack = [this](int t, int semitones)
    {
        if (tracksLocked() || !SongEdit::transposeTrack(song, t, semitones))
            return;
        publishSong();
        if (pianoRollOpen && pianoRoll.getTrack() == t)
            pianoRoll.reload();   // reload the notes
        timeline.repaint();
    };
    timeline.onPickInstrument = [this](int t) { openInstrumentPicker(t); };
    timeline.onClickInstrument = [this](int t)
    {
        // A plugin's name opens its own window; without one (or a plugin that is not loaded) the list of instruments.
        if (t >= 0 && t < (int) song.tracks.size() && song.tracks[(size_t) t].instrument == Instrument::vst
            && sequencer.getInstrumentPlugin(t) != nullptr && ! tracksLocked())
        {
            setArmedTrack(t);
            openInstrumentPluginWindow(t);
        }
        else
            openInstrumentPicker(t);
    };
    timeline.onSetLaneMute = [this](int t, int lane, bool on)
    {
        if (t < 0 || t >= (int) song.tracks.size() || lane < 0 || lane >= 16 || tracksLocked())
            return;
        auto& tk = song.tracks[(size_t) t];
        if (!on && lane >= (int) tk.laneSet.size())
            return;
        laneSettingsFor(tk, lane).muted = on;
        while (!tk.laneSet.empty() && tk.laneSet.back().isDefault())
            tk.laneSet.pop_back();
        publishSong();
        timeline.repaint();
    };
    timeline.onLaneSetting = [this](int t, int lane, int what) { laneSetting(t, lane, what); };
    timeline.onPickEffect = [this](int t) { showEffectsPopup(t); };
    timeline.onMoveClip = [this](int from, int clip, int to, double start, int lane) { moveClip(from, clip, to, start, lane); };
    timeline.onRenameClip = [this](int t, int i, const juce::String& name)
    {
        if (t >= 0 && t < (int) song.tracks.size() && i >= 0 && i < (int) song.tracks[(size_t) t].clips.size())
        {
            song.tracks[(size_t) t].clips[(size_t) i].name = name.toStdString();
            publishSong();
            timeline.repaint();
        }
    };
    timeline.onCopySound = [this](int t, int lane) { copySoundOf(t, lane); };
    timeline.onPasteSound = [this](int t, int lane) { pasteSoundTo(t, lane); };
    timeline.onSaveFavourite = [this](int t) { saveAsFavourite(t); };
    timeline.onRenameTrack = [this](int t, const juce::String& name)
    {
        if (t >= 0 && t < (int) song.tracks.size())
        {
            song.tracks[(size_t) t].name = name.toStdString();
            recordEdit();
        }
    };
    notices.onLayoutChanged = [this] { resized(); };
    addAndMakeVisible(notices);
    addChildComponent(clipPanel);
    clipPanel.onClose = [this] { closeClipSoundPanel(); };
    clipPanel.onWidth = [this](int w) { clipPanel.panelWidth = w; resized(); };
    clipPanel.onOverride = [this](int section, bool on)
    {
        clipSoundEdit("clipsound_override" + juce::String(section), [section, on](LaneSettings& o, const Track& tr, const Clip& c)
        {
            const auto& lane = laneSettingsOf(tr, c.lane);
            if (section == 0)
            {
                if (on && !o.ownSound) { o.ownSound = true; o.cutoff = lane.ownSound ? lane.cutoff : tr.cutoff; o.resonance = lane.ownSound ? lane.resonance : tr.resonance; o.env = lane.ownSound ? lane.env : tr.env; }
                else if (!on) o.ownSound = false;
            }
            else if (section == 1)
            {
                if (on && !o.ownPan) { o.ownPan = true; o.pan = lane.ownPan ? lane.pan : 0.0f; }
                else if (!on) o.ownPan = false;
            }
            else if (section == 3)
            {
                if (on && !o.ownFx)
                {
                    o.ownFx = true;   // starts as a copy of what the clip follows, so nothing changes in the sound
                    o.effects.clear();
                    for (const auto& e : lane.ownFx ? lane.effects : tr.effects)
                        if (e.type != EffectType::vst && (int) o.effects.size() < maxEffects)
                            o.effects.push_back(e);
                }
                else if (!on) { o.ownFx = false; o.effects.clear(); }
            }
            else
            {
                if (on && !o.ownArp) { o.ownArp = true; o.arp = lane.ownArp ? lane.arp : tr.arp; }
                else if (!on) o.ownArp = false;
            }
        });
    };
    clipPanel.onTone = [this](int which, float v) { clipSoundEdit("clipsound_tone", [which, v](LaneSettings& o, const Track&, const Clip&) { (which == 0 ? o.cutoff : o.resonance) = v; }); };
    clipPanel.onEnv = [this](const Env& e) { clipSoundEdit("clipsound_env", [e](LaneSettings& o, const Track&, const Clip&) { o.env = e; }); };
    clipPanel.onPan = [this](float p) { clipSoundEdit("clipsound_pan", [p](LaneSettings& o, const Track&, const Clip&) { o.pan = p; }); };
    clipPanel.onFxAdd = [this](EffectType type)
    {
        clipSoundEdit("clipsound_fxadd", [type](LaneSettings& o, const Track&, const Clip&)
        {
            if (!o.ownFx || (int) o.effects.size() >= maxEffects) return;
            EffectSlot slot;
            slot.type = type;
            for (int k = 0; k < 3; ++k)
                slot.p[k] = effectInfo(type).defaults[k];
            o.effects.push_back(slot);
        });
    };
    clipPanel.onFxRemove = [this](int n) { clipSoundEdit("clipsound_fxremove", [n](LaneSettings& o, const Track&, const Clip&) { if (n >= 0 && n < (int) o.effects.size()) o.effects.erase(o.effects.begin() + n); }); };
    clipPanel.onFxBypass = [this](int n, bool b) { clipSoundEdit("clipsound_fxbypass", [n, b](LaneSettings& o, const Track&, const Clip&) { if (n >= 0 && n < (int) o.effects.size()) o.effects[(size_t) n].bypass = b; }); };
    clipPanel.onFxParam = [this](int n, int k, float v) { clipSoundEdit("clipsound_fx" + juce::String(n) + "_" + juce::String(k), [n, k, v](LaneSettings& o, const Track&, const Clip&) { if (n >= 0 && n < (int) o.effects.size() && k >= 0 && k < 3) o.effects[(size_t) n].p[k] = v; }); };
    clipPanel.onArp = [this](const Arp& a) { clipSoundEdit("clipsound_arp", [a](LaneSettings& o, const Track&, const Clip&) { o.arp = a; }); };
    addChildComponent(vkBar);
    loadVkKeys();
    vkBar.onNoteOn = [this](int n) { handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOn(1, n, (juce::uint8) 100)); };
    vkBar.onNoteOff = [this](int n) { handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOff(1, n)); };
    addAndMakeVisible(timeline);

    pianoRoll.onChanged = [this] { publishSong(); timeline.repaint(); };
    pianoRoll.onAudition = [this](int pitch, bool on)
    {
        if (sequencer.isRecording())
            return;   // never let previews end up in a take
        if (on && pianoRoll.getTrack() >= 0 && pianoRoll.getTrack() < (int) song.tracks.size() && pianoRoll.getTrack() != armedTrack)
            setArmedTrack(pianoRoll.getTrack());   // the preview sounds on the piano roll's own track (instrument and arpeggiator)
        sequencer.addLiveMidi(on ? juce::MidiMessage::noteOn(1, pitch, 0.7f) : juce::MidiMessage::noteOff(1, pitch));
    };
    pianoRoll.onOpenArp = [this](int t, juce::Rectangle<int> area) { timeline.onOpenArp(t, area); };
    timeline.onToggleArp = pianoRoll.onToggleArp = [this](int t)
    {
        if (t >= 0 && t < (int) song.tracks.size())
        {
            song.tracks[(size_t) t].arp.on = !song.tracks[(size_t) t].arp.on;
            publishSong("arp" + juce::String(t));
            timeline.repaint();
        }
    };
    addChildComponent(pianoRoll);

    stepSeq.onChanged = [this] { publishSong(); timeline.repaint(); };
    stepSeq.onAudition = [this](int pitch, bool on)
    {
        if (sequencer.isRecording())
            return;
        if (on && stepSeq.getTrack() >= 0 && stepSeq.getTrack() < (int) song.tracks.size() && stepSeq.getTrack() != armedTrack)
            setArmedTrack(stepSeq.getTrack());
        sequencer.addLiveMidi(on ? juce::MidiMessage::noteOn(1, pitch, 0.7f) : juce::MidiMessage::noteOff(1, pitch));
    };
    const auto outputLatency = [this]
    {
        if (auto* d = deviceManager.getCurrentAudioDevice(); d != nullptr && d->getCurrentSampleRate() > 0.0)
            return (double) d->getOutputLatencyInSamples() / d->getCurrentSampleRate();
        return 0.0;
    };
    stepSeq.latencySeconds = outputLatency;
    pianoRoll.latencySeconds = outputLatency;
    timeline.latencySeconds = outputLatency;
    stepSeq.onSeek = [this](double beat) { seek(beat); };
    stepSeq.keyMask = [this] { return keyLockMask.load(); };
    stepSeq.onCreateClip = [this](int t) -> int
    {
        if (tracksLocked() || t < 0 || t >= (int) song.tracks.size())
            return -1;
        auto& clips = song.tracks[(size_t) t].clips;
        Clip c;
        c.length = song.barBeats();
        c.start = freeClipStart(clips, std::floor(sequencer.getPositionBeats() / song.barBeats()) * song.barBeats(), c.length, -1, true, 0);
        clips.push_back(c);
        const int idx = (int) clips.size() - 1;
        timeline.selectedClipTrack = t;
        timeline.selectedClip = idx;
        return idx;
    };
    addChildComponent(stepSeq);
    pianoRoll.onCreateClip = stepSeq.onCreateClip;   // a click into the empty note grid

    // The popup under a track or lane and the chain of the Sound view work alike.
    for (auto* panel : { &fxPanel, &soundChain })
    {
        auto& chain = *panel;
        chain.onAdd = [this, &chain](int t, EffectType type)
        {
            fxJustOpened = true;   // the popup grows: this click must not count as one beside it
            juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->fxJustOpened = false; });
            addEffect(t, type, chain.lane);
        };
        chain.onAddPlugin = [this, &chain](int t) { openEffectPicker(t, false, false, chain.lane, true); };
        chain.hasPlugins = [this] { return ! pluginHost.effects().empty(); };
        chain.onRemove = [this, &chain](int t, int slot)
        {
            auto& fx = fxList(t, chain.lane);
            if (slot >= 0 && slot < (int) fx.size())
            {
                captureVstStates();   // slots after this one shift down and reload from their saved state
                closePluginWindows();
                fx.erase(fx.begin() + slot);
                recordEdit();
                syncEffects();
                refreshChains();
            }
        };
        chain.onToggleBypass = [this, &chain](int t, int slot)
        {
            auto& fx = fxList(t, chain.lane);
            if (slot >= 0 && slot < (int) fx.size())
            {
                fx[(size_t) slot].bypass = !fx[(size_t) slot].bypass;
                recordEdit();
                syncEffects();
                refreshChains();
            }
        };
        chain.onParam = [this, &chain](int t, int slot, int param, float value)
        {
            auto& fx = fxList(t, chain.lane);
            if (slot >= 0 && slot < (int) fx.size())
            {
                fx[(size_t) slot].p[param] = value;
                recordEdit("fx" + juce::String(t * 100 + slot * 10 + param));
                syncEffects();
                refreshChains();
            }
        };
        chain.onMove = [this, &chain](int t, int from, int to) { moveEffect(t, from, to, chain.lane); };
        chain.onOpenPlugin = [this, &chain](int t, int slot)
        {
            if (t >= 0 && t < (int) song.tracks.size() && slot >= 0 && slot < (int) song.tracks[(size_t) t].effects.size())
                openPluginWindow(sequencer.getEffectPlugin(t, slot), "f" + juce::String(t) + "." + juce::String(slot),
                                 juce::String(song.tracks[(size_t) t].effects[(size_t) slot].vstName) + " - " + juce::String(song.tracks[(size_t) t].name));
        };
    }
    addChildComponent(fxPanel);

    tabs.onSelect = [this](int tab)
    {
        // a tab opens its panel; clicking the open tab again closes it (so does Esc)
        if (tab == 0)      { if (pianoRollOpen) closePianoRoll(); else openPianoRoll(); }
        else if (tab == 2) { if (stepsOpen) closeSteps(); else openSteps(); }
    };
    tabs.onMixer = [this] { toggleMixer(); };
    tabs.onMelodies = [this] { toggleInspiration(false); };
    tabs.onBeats = [this] { toggleInspiration(true); };
    tabs.onBeatBuilder = [this] { openBeatBuilder(); };
    followLineButton.onClick = [this] { setFollow(!followLine, followClip); };
    followClipButton.onClick = [this] { setFollow(followLine, !followClip); };
    followLineButton.setTooltip("Scroll along with the position line, which stays in the middle");
    followClipButton.setTooltip("Notes / Steps show the clip of the selected track that is playing");
    mixer.onSetVolume = timeline.onSetVolume;
    mixer.onSetPan = timeline.onSetPan;
    mixer.onSetMaster = [this](float v)
    {
        song.masterVolume = v;
        syncEngines();
        recordEdit("master");
        timeline.repaint();
    };
    timeline.onSetMaster = mixer.onSetMaster;
    mixer.onSetMute = timeline.onSetMute;
    timeline.onSetSolo = [this](int t, bool on) { setTrackSolo(t, on); };
    timeline.onSetLaneSolo = [this](int t, int lane, bool on)
    {
        if (t < 0 || t >= (int) song.tracks.size() || t >= maxTracks || lane < 0 || lane >= 32)
            return;
        if (on) soloedLanes[t] |= 1u << lane; else soloedLanes[t] &= ~(1u << lane);
        timeline.soloedLanes[t] = soloedLanes[t];
        timeline.repaint();
    };
    mixer.onSetSolo = timeline.onSetSolo;
    mixer.onSelectTrack = [this](int t) { setArmedTrack(t); };
    mixer.onOpenEffects = [this](int t)
    {
        showEffectsPopup(t);
    };
    addChildComponent(mixer);
    soundPanel.track = [this]() -> Track*
    {
        const int shownT = shownSoundTrack();
        if ((! trackActive && soundTrack < 0) || tracksLocked() || shownT < 0 || shownT >= (int) song.tracks.size())
            return nullptr;
        auto& tr = song.tracks[(size_t) shownT];
        const int lane = shownSoundLane();
        soundPanel.lane = lane;
        if (lane < 0)
            return &tr;
        laneSound = tr;
        const auto& ls = laneSettingsOf(tr, lane);
        if (ls.ownSound)
        {
            laneSound.cutoff = ls.cutoff;
            laneSound.resonance = ls.resonance;
            laneSound.env = ls.env;
        }
        laneSound.volume = ls.volume;
        if (ls.ownFx)
            laneSound.effects = ls.effects;
        return &laneSound;
    };
    soundPanel.onEdit = [this](const juce::String& key)
    {
        if (shownSoundLane() >= 0)
        {
            laneSoundEdited(key);
            return;
        }
        recordEdit(key + " " + juce::String(shownSoundTrack()));
        syncEngines();
        timeline.repaint();
    };
    // (Later: the button that is pressed moves with its view.)
    const auto moveSound = [this](bool right, bool floating)
    {
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this), right, floating]
        {
            if (safe != nullptr)
                safe->pinSound(true, right || floating, floating);
        });
    };
    soundPanel.onPin = [this, moveSound] { moveSound(false, soundPinned && ! soundSide && ! soundFloat); };
    soundPanel.onPinSide = [this, moveSound] { moveSound(true, soundPinned && soundSide && ! soundFloat); };
    soundPanel.onResize = [this](int width)
    {
        dockW = juce::jlimit(InstrumentPicker::minDockWidth, InstrumentPicker::maxDockWidth, width);
        resized();
    };
    soundScroll.setScrollBarsShown(true, false);
    soundScroll.setScrollBarThickness(8);
    soundScroll.setWantsKeyboardFocus(false);
    addChildComponent(soundScroll);
    sideGrip.onDragStart = [this] { sideSoundAtDragStart = soundFrame.getHeight() - 1; };   // (without the line shared with the list)
    sideGrip.onDrag = [this](int dy)
    {
        sideSoundH = juce::jmax(1, sideSoundAtDragStart - dy);   // dragging up makes the Sound view taller
        resized();
    };
    sideGrip.dotsOnly = true;
    addChildComponent(sideGrip);
    addChildComponent(melodyPanel);
    melodyPanel.toBack();   // popups open over it
    melodyPanel.onClose = [this] { showMelodies(false); };
    melodyPanel.onDock = [this]
    {
        melodiesRight = melodiesFloat || ! melodiesRight;
        melodiesFloat = melodyPanel.floating = false;
        resized();
        repaint();
    };
    melodyPanel.onFloat = [this]
    {
        if (melodiesFloat)
            melodiesRight = false;   // (in a window this button is "Dock bottom")
        melodiesFloat = melodyPanel.floating = ! melodiesFloat;
        resized();
        repaint();
    };
    melodyPanel.onAdd = [this](int i)
    {
        const bool any = SongEdit::validTrack(song, armedTrack);
        addMelody(i, any ? armedTrack : (int) song.tracks.size(), 0, sequencer.getPositionBeats());
    };
    melodyPanel.onRename = [this](int i) { renameMelody(i); };
    melodyPanel.onEdit = [this](int i)
    {
        if (i >= 0 && i < (int) melodies.size() && melodies[(size_t) i].beat)
            editBeat(i);
        else
            editMelody(i);
    };
    melodyPanel.onPreview = [this](int i) { previewMelody(i); };
    melodyPreview.onFinished = [this] { melodyPanel.setPlaying(-1); };
    melodyPreview.onPosition = [this](double beats) { melodyPanel.setPosition(beats); };
    melodyPanel.onRecord = [this] { if (melodyPanel.beats) openBeatBuilder(); else openMelodyRecorder(); };
    addChildComponent(recorderPanel);
    drumLibrary().apply();   // the kit is heard from the start
    beatPanel.onClose = [this] { closeBeatBuilder(); };
    beatPanel.onKitChanged = [this]
    {
        stepSeq.reload();
        stepSeq.repaint();
        pianoRoll.repaint();
    };
    beatPanel.onAdd = [this] { addBeat(); };
    beatPanel.onKeep = [this] { keepBeat(); };
    beatPanel.onUsed = [this] { grabKeyboardFocus(); };
    beatPanel.latencySeconds = [this] { return timeline.latencySeconds ? timeline.latencySeconds() : 0.0; };
    addChildComponent(beatPanel);
    recorderPanel.onClose = [this] { closeMelodyRecorder(); };
    recorderPanel.onRecord = [this] { recorderRecord(false); };
    recorderPanel.onContinue = [this] { recorderRecord(true); };
    recorderPanel.onPlay = [this] { recorderPlay(); };
    recorderPanel.onSave = [this] { saveRecordedMelody(); };
    recorderPanel.onInstrument = [this](int id) { chooseRecorderInstrument(id); };
    recorderPanel.onTempoSet = [this] { grabKeyboardFocus(); };
    melodyPanel.onCategory = [this](int i, juce::String name) { setMelodyCategory(i, name); };
    melodyPanel.onNewCategory = [this](int i) { askMelodyCategory(i); };
    melodyPanel.onPlayMarked = [this](int i) { playMelody(i); };
    melodyPanel.onReorder = [this](int from, int to)
    {
        const int n = (int) melodies.size();
        if (from < 0 || from >= n || to < 0 || to >= n || from == to)
            return;
        auto moved = melodies[(size_t) from];
        moved.category = melodies[(size_t) to].category;   // dropped among another category: it belongs there now
        melodies.erase(melodies.begin() + from);
        melodies.insert(melodies.begin() + to, moved);
        saveMelodies();
    };
    melodyPanel.onMark = [this](int i, double beats)
    {
        if (i >= 0 && i < (int) melodies.size())
            melodies[(size_t) i].from = beats;
    };
    melodyPanel.onDelete = [this](int i) { deleteMelody(i); };
    melodyPanel.onDrag = [this](int i, juce::Point<int> screen)
    {
        int t = 0, lane = 0;
        double beat = 0.0;
        if (i < (int) melodies.size() && timeline.dropSpot(timeline.getLocalPoint(nullptr, screen), t, lane, beat))
            timeline.showDropPreview(t, lane, beat, melodies[(size_t) i].clip().length);
        else
            timeline.clearDropPreview();
    };
    melodyPanel.onDrop = [this](int i, juce::Point<int> screen)
    {
        int t = 0, lane = 0;
        double beat = 0.0;
        timeline.clearDropPreview();
        if (timeline.dropSpot(timeline.getLocalPoint(nullptr, screen), t, lane, beat))
            addMelody(i, t, lane, beat);
    };
    melodyGrip.setUpright();
    melodyGrip.onDragStart = [this] { melodyWAtDragStart = melodyPanel.getWidth(); };
    melodyGrip.onDrag = [this](int dx) { melodyW = juce::jlimit(230, 700, melodyWAtDragStart - dx); resized(); repaint(); };
    addChildComponent(melodyGrip);
    for (auto* handle : { &listGrip, &soundGrip })
    {
        handle->setUpright();
        handle->onDragStart = [this] { columnWAtDragStart = soundScroll.isVisible() ? soundFrame.getWidth() : dock.getWidth(); };
        handle->onDrag = [this](int dx)
        {
            if (soundPanel.onResize)
                soundPanel.onResize(columnWAtDragStart - dx);
        };
        addChildComponent(handle);
    }
    soundPanel.onClose = [this] { toggleSound(); };
    soundPanel.onOpenPlugin = [this] { openInstrumentPluginWindow(shownSoundTrack()); };
    soundPanel.onRevert = [this]
    {
        auto* t = soundPanel.track();
        if (t == nullptr)
            return;
        if (const int lane = shownSoundLane(); lane >= 0)   // "Follow track": the lane gives up its own sound and effects
        {
            const auto& cur = laneSettingsOf(song.tracks[(size_t) shownSoundTrack()], lane);
            if (! cur.ownSound && ! cur.ownFx && cur.volume == 1.0f)
                return;   // it follows the track already
            auto& ls = laneSettingsFor(song.tracks[(size_t) shownSoundTrack()], lane);
            ls.ownSound = ls.ownFx = false;
            ls.effects.clear();
            ls.volume = 1.0f;
            publishSong();
            syncEffects();
            soundPanel.refresh();
            timeline.repaint();
            return;
        }
        startingTone(t->instrument, t->cutoff, t->resonance);
        t->env = Env();
        t->patch = {};
        t->volume = Track().volume;
        recordEdit();
        syncEngines();
        soundPanel.refresh();
        timeline.repaint();
    };
    soundPanel.trackIndex = [this] { return soundPanel.track() != nullptr ? shownSoundTrack() : -1; };
    soundChain.framed = false;
    soundPanel.setChain(soundChain);
    addChildComponent(soundPanel);
    dial.onSeek = [this](double beat) { seek(beat); };
    addChildComponent(dial);   // (hidden: the song overview wheel is not shown)
    grip.onDragStart = [this] { bottomHAtDragStart = mixerOpen ? mixerH : bottomH; };
    grip.onDrag = [this](int dy)
    {
        (mixerOpen ? mixerH : bottomH) = bottomHAtDragStart - dy;   // dragging up makes the panel taller
        resized();
    };
    addChildComponent(tabs);
    addChildComponent(grip);

    applyColours();
    juce::LookAndFeel::setDefaultLookAndFeel(&flatLook);   // dialogs use the app's look too
    menuBar.setLookAndFeel(&flatLook);
    menuBar.setWantsKeyboardFocus(false);
    addAndMakeVisible(menuBar);

    projectTabs.onSelect = [this](int i) { loadingSpinner.muted = false; switchProject(i); grabKeyboardFocus(); };
    projectTabs.onClose = [this](int i) { closeProject(i); };
    projectTabs.onNew = [this] { newProject(); };
    projectTabs.onRename = [this](int i, const juce::String& n) { renameProject(i, n); grabKeyboardFocus(); };
    projectTabs.onMove = [this](int from, int to) { moveProject(from, to); };
    addAndMakeVisible(projectTabs);

    pluginHost.onScanFinished = [this]
    {
        for (int t = 0; t < maxTracks; ++t)
            if (failedInstr[t])
            {
                loadedInstrId[t].clear();
                failedInstr[t] = false;
            }
        for (auto& row : failedFxKey)
            for (auto& k : row)
                k = 0;
        syncEngines();
        loadingSpinner.muted = false;   // the start is over: later loads show their popup

        if (manualScan)
        {
            manualScan = false;
            const auto instruments = (int) pluginHost.instruments().size(), effects = (int) pluginHost.effects().size();
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "VST3 scan finished",
                                                   "Found " + juce::String(instruments) + " instrument plugin(s) and " + juce::String(effects) + " effect plugin(s).");
        }
    };
    pluginHost.startScan();

    picker.onClosed = [this] { grabKeyboardFocus(); };
    addChildComponent(picker);
    dock.docked = true;
    dock.onResize = [this](int width)
    {
        dockW = juce::jlimit(InstrumentPicker::minDockWidth, InstrumentPicker::maxDockWidth, width);
        resized();
    };
    // Each button docks to its side; pressed on the side the list already is, it becomes a window of its own.
    dock.onPin = [this] { setInstrumentDock(true, false, ! listFloat && ! instrumentDockBottom); };
    dock.onPinBottom = [this] { const bool undock = ! listFloat && instrumentDockBottom; setInstrumentDock(true, ! undock, undock); };
    dockGrip.dotsOnly = true;
    dockGrip.onDragStart = [this] { dockHAtDragStart = dock.getHeight(); };
    dockGrip.onDrag = [this](int dy) { dockH = juce::jlimit(160, 900, dockHAtDragStart - dy); resized(); repaint(); };
    addChildComponent(dockGrip);
    dock.onCloseButton = [this] { closeInstrumentDock(); };
    dock.onClosed = [this] { grabKeyboardFocus(); };
    addChildComponent(dock);

    syncEngines();
    restoreLastSession();
    loadSettings();
    // settings.xml holds what was on screen last and also opens the panels; the view of the project in front goes over it
    // (it may be another one than then, and only now is the track area as tall as it will be).
    applyView(rememberedView(currentFile, cloudLink));
    rescanInputs();
    startTimerHz(30);
}

void MainComponent::applyColours()
{
    for (auto* b : { &playButton, &recButton, &clickButton, &loopButton, &quantizeButton, &followLineButton, &followClipButton })
    {
        b->setColour(juce::TextButton::buttonColourId, Palette::control);
        b->setColour(juce::TextButton::textColourOffId, Palette::text);
        b->setColour(juce::TextButton::textColourOnId, Palette::text);
    }
    for (auto* b : { &keyButton, &chordButton, &timeSigButton, &mixerButton })
    {
        b->setColour(juce::TextButton::buttonColourId, Palette::control);
        b->setColour(juce::TextButton::buttonOnColourId, Palette::accentOn);
        b->setColour(juce::TextButton::textColourOffId, Palette::text);
        b->setColour(juce::TextButton::textColourOnId, Palette::text);
    }
    for (auto* b : { &quantizeButton, &clickButton, &loopButton, &playButton, &followLineButton, &followClipButton })
        b->setColour(juce::TextButton::buttonOnColourId, Palette::accentOn);
    recButton.setColour(juce::TextButton::buttonOnColourId, Palette::recording);
    bpmSlider.setColour(juce::Slider::trackColourId, Palette::accent);
    bpmSlider.setColour(juce::Slider::backgroundColourId, Palette::control);
    bpmSlider.setColour(juce::Slider::thumbColourId, Palette::text);
    bpmSlider.setColour(juce::Slider::textBoxTextColourId, Palette::text);
    positionLabel.setColour(juce::Label::textColourId, Palette::text);
    getLookAndFeel().setColour(juce::PopupMenu::backgroundColourId, Palette::panel);
    getLookAndFeel().setColour(juce::PopupMenu::textColourId, Palette::text);
    getLookAndFeel().setColour(juce::PopupMenu::highlightedBackgroundColourId, Palette::accentOn);
    getLookAndFeel().setColour(juce::PopupMenu::highlightedTextColourId, Palette::text);
    getLookAndFeel().setColour(juce::PopupMenu::headerTextColourId, Palette::dim);
    getLookAndFeel().setColour(juce::ScrollBar::thumbColourId, Palette::control.brighter(0.3f));   // (not JUCE's blue)
    for (auto* laf : { &flatLook })
    {
        laf->setColour(juce::PopupMenu::backgroundColourId, Palette::panel);
        laf->setColour(juce::ScrollBar::thumbColourId, Palette::control.brighter(0.3f));
        laf->setColour(juce::PopupMenu::textColourId, Palette::text);
        laf->setColour(juce::PopupMenu::highlightedBackgroundColourId, Palette::accentOn);
        laf->setColour(juce::PopupMenu::highlightedTextColourId, Palette::text);
        laf->setColour(juce::PopupMenu::headerTextColourId, Palette::dim);
    }
    flatLook.setColour(juce::TextButton::buttonColourId, Palette::control);
    flatLook.setColour(juce::TextButton::textColourOffId, text);
    flatLook.setColour(juce::AlertWindow::backgroundColourId, Palette::bg);
    flatLook.setColour(juce::AlertWindow::textColourId, Palette::text);
    flatLook.setColour(juce::AlertWindow::outlineColourId, Palette::control);
}

void MainComponent::setTheme(int index)
{
    Palette::setTheme(index);
    applyColours();
    pianoRoll.applyColours();
    stepSeq.applyColours();
    timeline.applyColours();
    picker.applyColours();
    dock.applyColours();
    for (auto* c : { (juce::Component*) &fxPanel, (juce::Component*) &mixer })
        c->repaint();
    if (onThemeChanged)
        onThemeChanged();
    syncFloating();   // (the undocked windows take the new colours too)
    repaint();
}

MainComponent::~MainComponent()
{
    while (backupWriter.getNumJobs() > 0)
        juce::Thread::sleep(5);   // the last backup is finished before the app goes
    closeLaunchkey();   // before anything it looks at goes away
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    saveSettingsIfChanged();
    closeFloating();   // before the views in them go away
    deviceManager.removeChangeListener(&audioSaver);
    stopTimer();
    exportJob.reset();
    closePluginWindows();
    for (auto* b : { &playButton, &recButton, &clickButton, &loopButton, &quantizeButton, &followLineButton, &followClipButton, &chordButton, &keyButton, &timeSigButton, &mixerButton })
        b->setLookAndFeel(nullptr);
    bpmSlider.setLookAndFeel(nullptr);
    menuBar.setLookAndFeel(nullptr);
    for (auto& in : inputs)
        in->stop();
    deviceManager.removeAudioCallback(&previewPlayer);
    previewPlayer.setSource(nullptr);
    melodyPreview.stop();
    sequencer.divertTo = nullptr;
    deviceManager.removeAudioCallback(&recorderPlayer);
    recorderPlayer.setSource(nullptr);
    deviceManager.removeAudioCallback(&beatPlayer);
    beatPlayer.setSource(nullptr);
    deviceManager.removeAudioCallback(&player);
    player.setSource(nullptr);
}

juce::MouseCursor MainComponent::getMouseCursor()
{
    const auto p = getMouseXYRelative();   // the "MIDI: ..." text in the status row is clickable
    if (p.y >= getHeight() - statusH && p.x >= 12 && p.x < 12 + (virtualKeyboard ? 420 : 220))
        return juce::MouseCursor::PointingHandCursor;
    return juce::Component::getMouseCursor();
}

void MainComponent::mouseDown(const juce::MouseEvent& e)
{
    if (e.eventComponent == this && e.y >= getHeight() - statusH && e.x >= 12 && e.x < 12 + (virtualKeyboard ? 420 : 220))
    {
        showMidiMenu();   // the "MIDI: ..." text in the status row
        return;
    }
    // Receives clicks from all children. A click outside the open instrument list closes it.
    if (picker.isVisible())
    {
        if (pickerJustOpened)
            return;   // the same click opened it
        if (!picker.getBounds().contains(e.getEventRelativeTo(this).getPosition())
            && e.eventComponent != &vkBar && ! vkBar.isParentOf(e.eventComponent))   // (the on-screen piano plays what is tried out)
            picker.close();
        return;
    }
    if (soundOpen && ! soundPinned && ! soundJustOpened && ! soundPanel.getBounds().contains(e.getEventRelativeTo(this).getPosition())
        && ! (picker.isVisible() && picker.getBounds().contains(e.getEventRelativeTo(this).getPosition())))   // (adding an effect)
        toggleSound();   // a click outside closes the knobs unless they are pinned
    if (fxOpen && !fxJustOpened && !fxPanel.getBounds().contains(e.getEventRelativeTo(this).getPosition()))
        closeEffectsPopup();
    if (dynamic_cast<juce::TextEditor*>(e.eventComponent) == nullptr)   // keep the cursor in text fields
        grabKeyboardFocus();
}

void MainComponent::selectAllClips()
{
    std::vector<std::pair<int, int>> all;
    for (int t = 0; t < (int) song.tracks.size(); ++t)
        if (!trackActive || t == armedTrack)
            for (int i = 0; i < (int) song.tracks[(size_t) t].clips.size(); ++i)
                all.emplace_back(t, i);
    if (all.empty())
        return;
    timeline.selectedClipTrack = all.front().first;
    timeline.selectedClip = all.front().second;
    timeline.extraSel.assign(all.begin() + 1, all.end());
    timeline.repaint();
}

bool MainComponent::keyStateChanged(bool)
{
    if (virtualKeyboard)
        for (auto it = vkHeld.begin(); it != vkHeld.end();)
            if (!juce::KeyPress::isKeyCurrentlyDown(it->first))
            {
                handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOff(1, it->second));
                it = vkHeld.erase(it);
            }
            else
                ++it;
    if (virtualKeyboard)
        syncVkBar();
    return false;
}

bool MainComponent::spaceBar(bool repeat)
{
    if (exporting || dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent()) != nullptr)
        return false;
    if (recorderOpen.load())
        recorderPanel.commitTempo();   // (Space in the tempo's box records or plays, as in the web app)
    if (auto* editor = dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()))
        if (! editor->isEmpty())   // (an empty search box has no use for a space)
            return false;
    if (! repeat)
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)]
        {
            if (safe != nullptr)
                safe->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
        });
    return true;
}

bool MainComponent::keyPressed(const juce::KeyPress& k)
{
    if (beatOpen.load())   // the popup has Space, Esc and Ctrl+Z; only the computer keys as a piano work beside them
    {
        if (k == juce::KeyPress::escapeKey) { if (! beatPanel.cancelEditor()) closeBeatBuilder(); return true; }
        if (k == juce::KeyPress::spaceKey)  { beatPanel.togglePlay(); return true; }
        if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'Z') { beatPanel.undoStep(); return true; }
        if (! virtualKeyboard || k.getModifiers().isCommandDown())
            return true;
    }
    if (recorderOpen.load())   // the popup has Space and Esc; only the computer keys as a piano work beside them
    {
        if (k == juce::KeyPress::escapeKey) { closeMelodyRecorder(); return true; }
        if (k == juce::KeyPress::spaceKey)  { if (melodyRecorder.isRecording() || melodyRecorder.hasTake()) recorderPlay(); return true; }   // plays or stops, never records
        if (! k.getModifiers().isAnyModifierKeyDown() && k.getKeyCode() == 'R')
        {
            const auto now = juce::Time::getMillisecondCounter();
            if (now - recorderKeyMs > 600)   // (a held key repeats: only the first press counts)
            {
                recorderPanel.commitTempo();
                recorderRecord();
            }
            recorderKeyMs = now;
            return true;
        }
        const auto m = k.getModifiers();
        const int code = k.getKeyCode();
        if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { recorderPanel.removeSelected(); return true; }
        if (m.isCommandDown() && (code == 'Z' || code == 'Y')) { recorderPanel.undoStep(code == 'Y' || m.isShiftDown()); return true; }
        if (! virtualKeyboard && ! m.isAnyModifierKeyDown() && code == 'S') { recorderPanel.cutAtBar(); return true; }
        if (! virtualKeyboard || m.isCommandDown())
            return true;
    }
    if (virtualKeyboard)
    {
        const auto m = k.getModifiers();
        const auto ch = (char) juce::CharacterFunctions::toLowerCase(k.getTextCharacter());
        if (!m.isCommandDown() && !m.isCtrlDown() && !m.isAltDown() && (ch == 'z' || ch == 'x'))
        {
            releaseVirtualKeys();
            vkOctave = juce::jlimit(-3, 3, vkOctave + (ch == 'x' ? 1 : -1));
            syncVkBar();
            repaint();
            return true;
        }
        if (const int note = vkNoteFor(k); note >= 0)
        {
            if (vkHeld.find(k.getKeyCode()) == vkHeld.end())   // (a held key repeats: only the first press plays)
            {
                vkHeld[k.getKeyCode()] = note;
                handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOn(1, note, (juce::uint8) 100));
                syncVkBar();
            }
            return true;
        }
    }
    if (recorderOpen.load() || beatOpen.load())   // (no other shortcut may work on the project behind the popup)
        return true;

    if (stepRecording.load() && k == juce::KeyPress::spaceKey)
    {
        stepAdvance(1);   // a rest: the highlight moves on without a note
        return true;
    }
    if (stepRecording.load() && k == juce::KeyPress::backspaceKey)
    {
        stepBackspace();   // takes back the previous step
        return true;
    }
    if (pianoRollOpen && timeline.heldHeadBeat() < 0.0 && pianoRoll.handleKey(k))   // (a held position bar: Ctrl+V means clips)
        return true;

    if (k.getModifiers().isCommandDown())
    {
        const auto code = k.getKeyCode();
        const bool shift = k.getModifiers().isShiftDown();
        if (code == 'A' && !shift)
        {
            selectAllClips();   // Ctrl+A: every clip of the highlighted track (of all tracks when none is highlighted)
            return true;
        }
        if (code == 'K' && !shift)               toggleVirtualKeyboard();                                  // Ctrl+K: computer keys as a piano
        else if (code == 'S')                    saveProject(shift);
        else if (code == 'O')                    openProject();
        else if (code == 'D' && !shift)          duplicateSelectedClip();
        else if (code == 'C')                    copySelectedClip();
        else if (k.getKeyCode() == ',')           openAudioSettings();
        else if (code == 'X')                    cutSelectedClip();
        else if (code == 'V')                    pasteClip();
        else if (code == 'T')                    addTrack();                                              // Ctrl+T: new track
        else if (code == 'L')                                                                             // Ctrl+L: new lane on the active track
        {
            if (!tracksLocked() && armedTrack >= 0 && armedTrack < (int) song.tracks.size() && laneCountOf(song.tracks[(size_t) armedTrack]) < 16)
                timeline.onAddLane(armedTrack);
        }
        else if (code == 'N' || code == 'P')        newProject();   // Ctrl+N or Ctrl+P: new project
        else if (code == 'W')                    closeProject(activeProject);
        else if (code == 'Z' && !shift)          undo();
        else if (k.getKeyCode() == juce::KeyPress::homeKey) { seek(0.0); timeline.scrollToPlayhead(); }   // Ctrl+Home: very start of the song
        else if (code == 'Y' || (code == 'Z' && shift)) redo();
        else return false;
        return true;
    }

    const auto c = k.getTextCharacter();
    if (stepsOpen && (c == '+' || c == '-' || c == '0'))   // with the step sequencer open these zoom it, not the timeline
    {
        stepSeq.zoomX(c == '+' ? 1.25 : c == '-' ? 0.8 : 0.0, -1.0f);   // (around the middle)
        if (c == '0')
            stepSeq.zoomY(0.0);
        return true;
    }
    if (k == juce::KeyPress::escapeKey && ((picker.isVisible() && picker.auditions) || dock.auditioning())) { endInstrumentTrial(); return true; }
    if (k == juce::KeyPress::escapeKey && (pianoRollOpen || stepsOpen || mixerOpen || (soundOpen && ! soundPinned) || fxOpen)) { if (fxOpen) closeEffectsPopup(); else if (soundOpen && ! soundPinned) toggleSound(); else if (pianoRollOpen) closePianoRoll(); else if (stepsOpen) closeSteps(); else toggleMixer(); }
    else if (k == juce::KeyPress::escapeKey && trackActive && ! tracksLocked() && timeline.onToggleTrack)
    {
        timeline.onToggleTrack(armedTrack);   // no track is highlighted any more
        timeline.repaint();
    }
    else if (k == juce::KeyPress::returnKey)                                   openPreferredPanel();
    else if (k == juce::KeyPress::spaceKey)                                    togglePlay();
    else if (c == 'r' || c == 'R')                                             handleRecordKey();
    else if (c == 'm' || c == 'M')   // short: mutes (when let go, see pollRecordHold); long: the melody recorder
    {
        if (mKeyDownMs == 0 && ! mLongFired)
            mKeyDownMs = juce::jmax<juce::uint32>(1, juce::Time::getMillisecondCounter());
    }
    else if (k == juce::KeyPress::tabKey)                                      cycleArmedTrack();
    else if (k == juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0))   // the previous track
        setArmedTrack((armedTrack + (int) song.tracks.size() - 1) % (int) song.tracks.size());
    else if (c == 'h' || c == 'H')                                             toggleChordMode();
    else if (c == 't' || c == 'T')                                             addTrack();
    else if (c == 'i' || c == 'I')                                             openInstrumentPicker(armedTrack);
    else if (c == 'l' || c == 'L')                                             toggleLoopSelectedClip();
    else if (c == 'p' || c == 'P')                                             openInstrumentPluginWindow(armedTrack);
    else if (c == 'g' || c == 'G')                                             { if (stepsOpen) closeSteps(); else openSteps(); }
    else if (k == juce::KeyPress::F2Key)                                       timeline.startRename(armedTrack);
    else if (c == 'j' || c == 'J')                                             timeline.scrollToPlayhead();
    else if (c == 'e' || c == 'E')                                             showEffectsPopup(armedTrack);
    else if (c == 'x' || c == 'X')                                             toggleMixer();
    else if (c == '+')                                                         timeline.zoomBy(1.25);
    else if (c == '-')                                                         timeline.zoomBy(0.8);
    else if (c == '0')                                                         timeline.zoomBy(0.0);
    else if (c == 'k' || c == 'K')                                             addMarkerAt(sequencer.getPositionBeats());
    else if (c == 'd' || c == 'D')                                             duplicateSelectedClip();
    else if (c == 's' || c == 'S')                                             { if (!cutRecordingClip()) splitSelectedClip(); }
    else if (k == juce::KeyPress::homeKey || k == juce::KeyPress::endKey)
    {
        // Start / end of the active track's material (whole song start if the track is empty).
        double first = 0.0, last = 0.0;
        bool any = false;
        for (const auto& cl : song.tracks[(size_t) armedTrack].clips)
        {
            first = any ? juce::jmin(first, cl.start) : cl.start;
            last = juce::jmax(last, cl.start + cl.length);
            any = true;
        }
        seek(k == juce::KeyPress::homeKey ? first : last);
        timeline.scrollToPlayhead();
    }
    else if (k == juce::KeyPress::upKey)                                       setArmedTrack(juce::jmax(0, armedTrack - 1));
    else if (k == juce::KeyPress::downKey)                                     setArmedTrack(juce::jmin((int) song.tracks.size() - 1, armedTrack + 1));
    else if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
    {
        if (stepsOpen && stepSeq.deleteSelected()) {}            // a step is highlighted in the step sequencer: delete just that step
        else if (timeline.selectedClip >= 0) deleteSelectedClip();   // a clip is selected: delete it
        else                            confirmDeleteTrack(armedTrack);   // otherwise the selected (armed) track, after asking
    }
    else return false;
    return true;
}

void MainComponent::setFollow(bool line, bool clip)
{
    followLine = timeline.followHead = stepSeq.keepHeadCentred = line;
    followClip = clip;
    followLineButton.setToggleState(line, juce::dontSendNotification);
    followClipButton.setToggleState(clip, juce::dontSendNotification);
    tabs.repaint();
}

// "Follow clip": while the song plays, the open Notes / Steps view moves on to the clip of the selected track under the line.
void MainComponent::followPlayingClip()
{
    if (!followClip || !(pianoRollOpen || stepsOpen) || !sequencer.isPlaying() || sequencer.isRecording() || stepRecording.load())
    {
        followedClip = { -1, -1 };
        return;
    }
    if (!SongEdit::validTrack(song, armedTrack) || timeline.allSelected().size() > 1)   // (several clips are edited together: stay on them)
        return;
    if (juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()
        || juce::Component::getCurrentlyModalComponent() != nullptr)   // (an open menu acts on the clip it was opened on)
        return;
    const double head = sequencer.getPositionBeats();
    const auto& tr = song.tracks[(size_t) armedTrack];
    auto covers = [&](int i)
    {
        if (i < 0 || i >= (int) tr.clips.size())
            return false;
        const auto& c = tr.clips[(size_t) i];
        return head >= c.start && head < c.start + c.length && !clipSilent(tr, c);
    };
    // Takes overlap: stay on the one already followed or shown while it is still playing, otherwise the topmost.
    const int shown = stepsOpen ? (stepSeq.getTrack() == armedTrack ? stepSeq.getClip() : -1)
                                : (pianoRoll.getTrack() == armedTrack ? pianoRoll.getClip() : -1);
    int found = followedClip.first == armedTrack && covers(followedClip.second) ? followedClip.second : covers(shown) ? shown : -1;
    if (found < 0)
        for (int i = 0; i < (int) tr.clips.size(); ++i)
            if (covers(i) && (found < 0 || tr.clips[(size_t) i].lane < tr.clips[(size_t) found].lane))
                found = i;
    if (found < 0 || followedClip == std::make_pair(armedTrack, found))
        return;   // a gap, or nothing new: a clip clicked in the meantime stays
    followedClip = { armedTrack, found };
    if (stepsOpen && shown != found)
        stepSeq.setClip(armedTrack, found);
    if (pianoRollOpen && shown != found)
        pianoRoll.setClip(armedTrack, found);
    // The highlight on the tracks moves along, so it always marks what Notes / Steps show.
    // (Not with Loop on: the loop is taken from the highlight.)
    if (!loopEnabled && clipSolo.first < 0)
    {
        timeline.extraSel.clear();
        timeline.selectedClipTrack = armedTrack;
        timeline.selectedClip = found;
        timeline.repaint();
    }
}

// Drawing the Notes view and the dial 30 times a second is wasted while nothing happens. They are redrawn while something
// moves and for a moment after a change; twice a second otherwise, so that nothing can stay out of date.
void MainComponent::repaintChangedViews()
{
    juce::uint64 sig = 1469598103934665603ull;
    auto add = [&sig](juce::uint64 v) { sig = (sig ^ v) * 1099511628211ull; };
    add((juce::uint64) (sequencer.getPositionBeats() * 1000.0));
    add((juce::uint64) editSerial);
    add((juce::uint64) activeProject);
    add((juce::uint64) armedTrack);
    add((juce::uint64) Palette::currentTheme);
    for (int p = 0; p < 128; ++p)
        if (sequencer.isNoteHeld(p))
            add((juce::uint64) p + 1);

    if (sig != viewSig || sequencer.isPlaying() || sequencer.isRecording() || stepRecording.load() || pianoRoll.animating()
        || juce::ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown())
        viewSettle = 30;
    viewSig = sig;

    if (viewSettle > 0)
        --viewSettle;
    else if (tick % 15 != 0)
        return;
    dial.repaint();
    if (pianoRollOpen)
        pianoRoll.repaint();
}

void MainComponent::timerCallback()
{
    if (exporting)
        return;   // the export drives the engine: nothing else may touch it meanwhile
    pollRecordHold();
    updateLaunchkey();
    updateCpuMeter();
    if (statusMessage.isNotEmpty() && (juce::int32) (juce::Time::getMillisecondCounter() - statusMessageUntilMs) >= 0)
    {
        statusMessage = {};   // the 5 seconds are over
        repaint();
    }
    if (silentNoticeUntilMs != 0 && (juce::int32) (juce::Time::getMillisecondCounter() - silentNoticeUntilMs) >= 0)
    {
        silentNoticeUntilMs = 0;
        notices.clear("silent");
    }
    if (++tick % 30 == 0)
    {
        rescanInputs();
        updateNotices();
        saveSettingsIfChanged();
    }
    // The empty grid's track got a clip another way (recording, the steps, a paste): Notes shows it.
    if (pianoRollOpen && pianoRoll.getClip() < 0 && ! pianoRoll.isMouseButtonDown (true))
        if (const int i = defaultClipFor(pianoRoll.getTrack()); i >= 0)
            pianoRoll.setClip(pianoRoll.getTrack(), i);
    if (pianoRollOpen && pianoRoll.inGroup() && editSerial != rollSerialSeen)
    {
        rollSerialSeen = editSerial;
        if (!pianoRoll.takeOwnEdit())
            pianoRoll.reload();   // the song changed from outside (undo, moving a clip ...): show the clips again
    }
    if (stepsOpen && stepSeq.inGroup() && editSerial != stepSerialSeen)
    {
        stepSerialSeen = editSerial;
        if (!stepSeq.takeOwnEdit())
            stepSeq.reload();
    }
    if (tick % 30 == 0)
    {
        autoSaveToCloud();
        syncMelodies();
    }
    if (editSerial != backedUpSerial && juce::Time::getMillisecondCounter() - lastEditMs > 1000)
    {
        backedUpSerial = editSerial;   // an edit was made and the user paused for a second: back it up right away
        saveSession(true);
    }
    else if (tick % 30 == 0)   // the list of open projects is kept up to date; the backups of unsaved ones are refreshed every 30 s
    {
        backupDue = backupDue || tick % 900 == 0;
        const bool now = backupDue && ! sequencer.isPlaying();   // (reading the plugins' settings would be felt while playing)
        if (now)
            backupDue = false;
        saveSession(now);
    }

    refreshProjectTabs();
    if (auto* top = getTopLevelComponent())
        if (const auto t = projectTitle(); t != shownTitle)
        {
            shownTitle = t;
            top->setName(t);
        }

    if (chordMode.load() && tick % 6 == 0)
        updateChordScale();

    if (song.tracks.size() != soloTrackCount)   // tracks were added or removed: the indices no longer mean the same tracks
    {
        soloTrackCount = song.tracks.size();
        std::fill(std::begin(soloed), std::end(soloed), false);
        std::fill(std::begin(soloedLanes), std::end(soloedLanes), 0u);
    }
    unsigned soloMask = 0;
    for (int t = 0; t < maxTracks; ++t)
    {
        if (soloed[t]) soloMask |= 1u << t;
        timeline.soloed[t] = mixer.soloed[t] = soloed[t];
        timeline.soloedLanes[t] = soloedLanes[t];
    }
    sequencer.setSoloMask(soloMask);
    sequencer.setSoloLanes(soloedLanes);
    sequencer.setSoloTrack(-1);   // highlighting a track or opening the piano roll never isolates it: only S buttons and highlighted clips do

    // Which clips are highlighted does not change what is played (the position line decides); it only sets the range the Loop button repeats.
    {
        auto sel = timeline.allSelected();
        sel.erase(std::remove_if(sel.begin(), sel.end(), [&](const std::pair<int, int>& p)
        {
            return p.first < 0 || p.first >= (int) song.tracks.size() || p.second < 0 || p.second >= (int) song.tracks[(size_t) p.first].clips.size();
        }), sel.end());
        if (sel != lastSolo && ! loopEnabled)   // (with Loop on it keeps its clips: highlighting another clip does not change it)
        {
            lastSolo = sel;
        }
    }

    // Playback stops by itself: at the end of the selected clip, else at the end of the last clip of an unmuted track.
    // Only if it started before that point, and never while recording.
    {
        const bool playing = sequencer.isPlaying() && !sequencer.isRecording() && !loopActive;   // (a loop never ends by itself)
        if (!playing)
            stopAtBeat = -1.0;
        else
        {
            const double pos = sequencer.getPositionBeats();
            const double end = playbackEnd();
            if (!wasPlayingForStop)
                stopAtBeat = (end >= 0.0 && pos < end) ? 1.0 : -1.0;   // here: "armed" flag, 1 = started before the end

            // Playback that started before the end stops there. Started behind the end (or jumped there) it only keeps running
            // with the metronome on (practising along to the click); without it nothing is left to hear, so it stops.
            if (end >= 0.0 && pos >= end && (stopAtBeat >= 0.0 || !sequencer.isMetronomeOn()))
            {
                stopAtBeat = -1.0;
                stopAll();
            }
        }
        wasPlayingForStop = playing;
    }

    // Meters: the sequencer hands out peaks once, so they are read here and shared by timeline and mixer.
    for (int t = 0; t < maxTracks; ++t)
        meterLevels[t] = juce::jmax(sequencer.takePeak(t), meterLevels[t] * 0.86f);
    masterMeter = juce::jmax(sequencer.takeMasterPeak(), masterMeter * 0.86f);
    for (int t = 0; t < maxTracks; ++t)
        timeline.meterLevels[t] = meterLevels[t];
    timeline.repaintMeters();
    {
        static const double snaps[] = { 1.0, 0.5, 0.25, 0.125 };
        timeline.clipSnap = snaps[juce::jlimit(0, 3, pianoRoll.getSnapIndex())];
    }
    {
        const bool noSelection = ! trackActive && timeline.selectedClip < 0 && timeline.allSelected().empty();
        pianoRoll.setNothingSelected(noSelection);
        stepSeq.setNothingSelected(noSelection);
        const bool edits = pianoRollOpen && ! noSelection;
        const int et = edits ? pianoRoll.getTrack() : -1, ec = edits ? pianoRoll.getClip() : -1;
        if (et != timeline.editTrack || ec != timeline.editClip)
        {
            timeline.editTrack = et;
            timeline.editClip = ec;
            timeline.repaint();   // dim everything but the clip open in the piano roll
        }

        juce::String what;
        if (pianoRollOpen && et >= 0 && et < (int) song.tracks.size() && ec >= 0 && ec < (int) song.tracks[(size_t) et].clips.size())
        {
            const auto& tr = song.tracks[(size_t) et];
            const auto& c = tr.clips[(size_t) ec];
            const int b0 = (int) std::floor(c.start / song.barBeats()) + 1, b1 = juce::jmax(b0, (int) std::ceil((c.start + c.length) / song.barBeats()));
            what = juce::String(tr.name) + "  " + juce::String::charToString(0x00b7) + "  Clip " + juce::String(ec + 1)
                   + "  " + juce::String::charToString(0x00b7) + "  bar" + (b1 > b0 ? "s " + juce::String(b0) + juce::String::charToString(0x2013) + juce::String(b1) : " " + juce::String(b0));
        }
        if (what != tabs.editing)
        {
            tabs.editing = what;
            tabs.repaint();
        }
    }
    layoutEffectsPopup();
    if (mixerOpen)
        mixer.setLevels(meterLevels, masterMeter);

    sequencer.drainRecorded(recBuffer);
    if (finalizePending && juce::Time::getMillisecondCounterHiRes() >= finalizeAtMs)
        finalizeRecording();

    const bool playing = sequencer.isPlaying(), recording = sequencer.isRecording();
    if (recording && recLooping)
        commitLoopPasses();
        playButton.setToggleState(playing && !recording, juce::dontSendNotification);
    recButton.setToggleState(recording || stepRecording.load(), juce::dontSendNotification);
    if (recButton.getToggleState())
        recButton.repaint();   // the dot pulses while recording
    clickButton.setToggleState(sequencer.isMetronomeOn(), juce::dontSendNotification);
    quantizeButton.setToggleState(quantizeRec, juce::dontSendNotification);
    updateLoop();   // (also lights the Loop button)
    refreshClipPanel();
    bpmSlider.setEnabled(!playing && !finalizePending);
    timeSigButton.setEnabled(!playing && !finalizePending);
    mixerButton.setToggleState(mixerOpen, juce::dontSendNotification);
    timeSigButton.setButtonText(juce::String(song.timeSigNum) + "/" + juce::String(song.timeSigDen));

    const double beat = sequencer.getPositionBeats();
    if (beat < 0.0)
        positionLabel.setText(juce::String(juce::jlimit(1, 3, (int) std::ceil(-(beat - recStartBeat) - 1.0e-9))), juce::dontSendNotification);
    else
        positionLabel.setText(juce::String::formatted("%d.%d", (int) (beat / song.barBeats()) + 1, (int) std::fmod(beat, song.barBeats()) + 1),
                              juce::dontSendNotification);

    // Show the take as it is being played (notes still held grow up to the playhead).
    timeline.countdown = (recording && !recLooping && beat < recStartBeat) ? juce::jlimit(1, 3, (int) std::ceil(recStartBeat - beat - 1.0e-9)) : 0;
    // After stopping, the take stays visible until it has been turned into a clip (no flicker in between).
    timeline.showLive = recording || finalizePending;
    if (recording || finalizePending)
    {
        if (recLooping)
        {
            // Loop recording: show only the current pass, folded back into the loop.
            const double length = recLoopHi - recLoopLo;
            const int pass = recording ? sequencer.getLoopPasses() : recPasses;
            const auto notes = collectRecordedNotes((recording ? beat : recEndBeat) + pass * length);
            const auto passes = splitIntoPasses(notes, recLoopLo, length, pass);
            timeline.liveStart = pass > 0 ? recLoopLo : recStartBeat;
            timeline.liveNotes = passes[(size_t) pass];
        }
        else
        {
            timeline.liveStart = recStartBeat;
            timeline.liveNotes = collectRecordedNotes(recording ? beat : recEndBeat);
        }
    }
    else
    {
        timeline.liveNotes.clear();
    }

    timeline.trackHeldNotes();
    followPlayingClip();
    timeline.followPlayhead();
    if (pianoRollOpen && followLine)
        pianoRoll.followHead();
    if (! recorderOpen.load() && ! beatOpen.load() && timeline.needsFullRepaint())   // (behind a popup it would only slow the popup down)
        timeline.repaint();   // while playing only when a note starts or ends; the position line moves by itself
    repaintChangedViews();
    if (soundOpen)
        soundPanel.refresh();
    refreshInstrumentDock();
    if (stepsOpen)
    {
        syncStepSequencer();
    }
}

// Not pinned, the knobs float next to the track they belong to.
void MainComponent::placeSoundPopup()
{
    const int w = juce::jmin(getWidth() - 16, 1700), h = SoundPanel::height;
    int y = getHeight() - statusH - BottomTabs::height - h - 4;
    if (armedTrack >= 0 && armedTrack < (int) song.tracks.size())
    {
        const int below = timeline.getY() + (shownSoundLane() >= 0 ? timeline.laneFxAnchor(shownSoundTrack(), shownSoundLane()).y + 4
                                                                    : timeline.instrumentAnchor(shownSoundTrack()).y + 6);
        y = below + h <= y + h ? below : juce::jmax(8, below - h - 56);
    }
    soundPanel.setBounds(8, y, w, h);
    soundPanel.toFront(false);
}

void MainComponent::resized()
{
    recorderPanel.setBounds(getLocalBounds());
    beatPanel.setBounds(getLocalBounds());
    if (busyOverlay != nullptr)
        busyOverlay->setBounds(getLocalBounds());
    auto r = getLocalBounds();
    menuBar.setBounds(r.removeFromTop(menuH));
    projectTabs.setBounds(r.removeFromTop(tabsH));
    r.removeFromBottom(statusH);
    auto bar = r.removeFromTop(topBarH).reduced(10, 10);
    {
        const auto noticeArea = r.removeFromTop(notices.heightNeeded());   // (below the transport buttons; the tracks move down)
        notices.setBounds(noticeArea);
        notices.setVisible(noticeArea.getHeight() > 0);
    }

    chordButton.setBounds(12 + (virtualKeyboard ? 420 : 220) + 8, getHeight() - statusH + 1, 64, statusH - 2);
    vkBar.setBounds(vkBar.isVisible() ? r.removeFromBottom(VirtualKeyboardBar::height) : juce::Rectangle<int>());   // (above the status row: the piano for the computer keys)
    dial.setBounds(bar.withWidth(bar.getHeight()));   // song overview on the left
    followLineButton.setBounds(bar.getX() + bar.getHeight() + 14, bar.getY(), 104, bar.getHeight());
    followClipButton.setBounds(followLineButton.getRight() + 8, bar.getY(), 104, bar.getHeight());

    // Transport: Play and Record sit exactly in the middle of the window; the metronome and loop buttons follow to their right.
    {
        const int centreX = getWidth() / 2;
        const int pairW = 44 + 8 + 44;
        const int x0 = centreX - pairW / 2;
        auto place = [&](juce::Component& c, int x, int w) { c.setBounds(x, bar.getY(), w, bar.getHeight()); };
        place(playButton, x0, 44);
        place(recButton, x0 + 52, 44);
        place(clickButton, x0 + pairW + 16, 44);
        place(loopButton, x0 + pairW + 16 + 44 + 8, 62);
    }
    quantizeButton.setBounds(bar.removeFromRight(96));   // far right
    bar.removeFromRight(8);
    keyButton.setBounds(bar.removeFromRight(112));
    bar.removeFromRight(16);

    positionLabel.setBounds(bar.removeFromRight(86));
    bar.removeFromRight(8);
    bpmSlider.setBounds(bar.removeFromRight(86));
    bar.removeFromRight(8);
    timeSigButton.setBounds(bar.removeFromRight(56));


    // Bottom: the tab strip (Notes | Steps ... Mixer) always sits at the very bottom; the open panel (notes, steps or the mixer - never two) is above it.
    const bool bottomOpen = pianoRollOpen || stepsOpen;
    tabs.setVisible(true);
    {
        // The track view keeps its size: the open panel slides over its lower part instead of squeezing it.
        const int minH = stepsOpen ? 230 : 150;
        bottomH = juce::jlimit(minH, juce::jmax(minH, r.getHeight() * 7 / 10), bottomH);   // (strip + panel)
        tabs.active = stepsOpen ? 2 : pianoRollOpen ? 0 : -1;
        tabs.mixerOpen = mixerOpen;
        tabs.melodiesOpen = melodiesOpen && ! melodyPanel.beats;
        tabs.beatsOpen = melodiesOpen && melodyPanel.beats;
        tabs.notesEnabled = ! song.tracks.empty();   // a track without notes shows the empty grid
        tabs.setBounds(r.removeFromBottom(BottomTabs::height));
        tabs.repaint();
        dock.setVisible(instrumentDock && ! instrumentDockClosed && dock.isVisible());
        hostSoundPanel();
        const bool shownList = instrumentDock && ! instrumentDockClosed, right = soundOpen && soundPinned && soundSide && ! soundFloat;
        const bool listed = shownList && ! instrumentDockBottom && ! listFloat, listedLow = shownList && instrumentDockBottom && ! listFloat;   // at the right / the bottom
        dockGrip.setVisible(listedLow);
        sideGrip.setVisible(listed && right);
        listGrip.setVisible(listed);
        soundGrip.setVisible(right);
        repaint();   // (the frame of the column is drawn here: where it was before must be cleared)
        if (listed || right)
        {
            auto column = r.removeFromRight(juce::jmin(dockW, juce::jmax(InstrumentPicker::minDockWidth, getWidth() / 2)));   // (the track view and the open panel make room)
            if (right)
            {
                // Below the instrument list when that is docked too, which keeps at least two fifths of the column.
                if (listed)
                {
                    constexpr int least = 150;   // either of the two stays usable
                    const int wanted = sideSoundH > 0 ? sideSoundH : juce::jmin(soundPanel.sideHeight(column.getWidth()), column.getHeight() * 3 / 5);
                    soundFrame = column.removeFromBottom(juce::jlimit(least, juce::jmax(least, column.getHeight() - least), wanted));
                    soundFrame.setTop(soundFrame.getY() - 1);   // one line between the two
                    sideGrip.setBounds(soundFrame.getX(), soundFrame.getY() - PanelGrip::height / 2, soundFrame.getWidth(), PanelGrip::height);
                }
                else
                    soundFrame = column;
                soundScroll.setBounds(soundFrame.reduced(1));
                soundPanel.fitSide(true);
            }
            if (listed)
                dock.setBounds(column);
            sideGrip.toFront(false);
            const auto onEdge = [](PanelGrip& handle, juce::Rectangle<int> view)
            {
                handle.setBounds(view.getX() - PanelGrip::height / 2, view.getCentreY() - 24, PanelGrip::height, 48);
                handle.toFront(false);
            };
            if (listed)
                onEdge(listGrip, column);
            if (right)
                onEdge(soundGrip, soundFrame);
        }
        melodyPanel.setVisible(melodiesOpen);
        const bool melodiesColumn = melodiesOpen && melodiesRight && ! melodiesFloat;
        melodyGrip.setVisible(melodiesColumn);
        if (melodiesColumn)   // its own column, left of the instruments and the Sound view
        {
            const auto side = r.removeFromRight(juce::jmin(melodyW, juce::jmax(230, getWidth() / 3)));
            melodyPanel.setBounds(side);
            melodyGrip.setBounds(side.getX() - PanelGrip::height / 2, side.getCentreY() - 24, PanelGrip::height, 48);
            melodyGrip.toFront(false);
        }
        {
            if (melodiesOpen && ! melodiesRight && ! melodiesFloat)
                melodyPanel.setBounds(r.removeFromBottom(juce::jmin(196, r.getHeight() / 2)));
            if (melodiesOpen)
                melodyPanel.refresh(melodiesRight, song.barBeats());
            if (soundOpen && soundPinned && ! soundSide)
                soundPanel.setBounds(r.removeFromBottom(SoundPanel::height));   // (notes, steps and mixer open above it)
            if (listedLow)   // above the Sound view, as at the right
            {
                const auto low = r.removeFromBottom(juce::jlimit(160, juce::jmax(160, r.getHeight() * 7 / 10), dockH));
                dock.setBounds(low);
                dockGrip.setBounds(low.getX(), low.getY() - PanelGrip::height / 2, low.getWidth(), PanelGrip::height);
                dockGrip.toFront(false);
            }
            auto tl = r;   // (the clip sound panel takes the right edge of the track view)
            if (listed || right || melodiesColumn)
                tl.removeFromRight(14);   // clips and highlight outlines do not stick to the panels at the right
            if (clipPanelOpen)
                tl.removeFromRight(clipPanel.panelWidth);
            timeline.setBounds(tl);   // r is now everything above the tab strip
        }
        mixerH = juce::jlimit(150, juce::jmax(150, r.getHeight() * 7 / 10), mixerH);
        const int panelH = mixerOpen ? mixerH : bottomOpen ? bottomH - BottomTabs::height : 0;
        auto panel = r.removeFromBottom(panelH);
        grip.setVisible(bottomOpen || mixerOpen);
        if (bottomOpen || mixerOpen)
            grip.setBounds(panel.removeFromTop(PanelGrip::height));   // the handle sits above the panel's own content
        grip.toFront(false);
        if (clipPanelOpen)
            clipPanel.setBounds(r.removeFromRight(clipPanel.panelWidth));   // (above the open notes / steps / mixer panel)
        pianoRoll.setBounds(panel);
        stepSeq.setBounds(panel);
        mixer.setBounds(panel);
        if (soundOpen && ! soundPinned)
            placeSoundPopup();
        timeline.setBottomCover(panelH);   // the open panel hides the lower part of the tracks: they can be scrolled up above it
    }
    layoutEffectsPopup();
    syncFloating();
}

void MainComponent::updateCpuMeter()
{
    cpuPeak = juce::jmax(cpuPeak, (float) deviceManager.getCpuUsage());
    const auto now = juce::Time::getMillisecondCounter();
    if (now - cpuShownMs < 1000)
        return;
    cpuShownMs = now;
    const int percent = juce::roundToInt(cpuPeak * 100.0f), lost = juce::jmax(0, deviceManager.getXRunCount());
    cpuPeak = 0.0f;
    if (percent != cpuPercent || lost != dropouts)
    {
        cpuPercent = percent;
        dropouts = lost;
        repaint(0, getHeight() - statusH, getWidth(), statusH);
    }
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(bg);
    if (soundScroll.isVisible() && soundScroll.getParentComponent() == this)   // the frame of the Sound view docked right (also below its content)
    {
        g.setColour(Palette::rowWhite);
        g.fillRect(soundFrame);
        g.setColour(Palette::panelEdge);
        g.drawRect(soundFrame, 1);
    }
    g.setColour(Palette::rollBg);   // the transport row: the same dark colour as the piano roll's tool bar (and the notice strip below it)
    g.fillRect(0, menuH + tabsH, getWidth(), topBarH);
    g.setColour(Palette::gridBar.withAlpha(0.45f));   // divider between the project tabs and the transport row
    g.fillRect(0, menuH + tabsH, getWidth(), 1);
    g.setColour(dim);
    g.setFont(Palette::fs(12.0f));
    auto area = juce::Rectangle<int>(12, getHeight() - statusH, getWidth() - 24, statusH);
    g.drawText("MIDI: " + deviceNames.trim().replace("\n", ", ") + (virtualKeyboard ? "  +  virtual keyboard" : ""), area.removeFromLeft(virtualKeyboard ? 420 : 220), juce::Justification::centredLeft);
    // The load meter takes only the width of its text, and stands to the right of the "Chords" button while that is there.
    if (chordButton.isVisible())
        area.setLeft(chordButton.getRight());
    area.removeFromLeft(chordButton.isVisible() ? 12 : 16);
    const juce::String load = "Audio CPU " + juce::String(cpuPercent) + " %"
                              + (dropouts > 0 ? "   " + juce::String(dropouts) + (dropouts == 1 ? " dropout" : " dropouts") : juce::String());
    g.setColour(cpuPercent >= 90 ? Palette::alert : cpuPercent >= 70 ? Palette::amber : dim);
    g.drawText(load, area.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), load) + 4), juce::Justification::centredLeft);
    area.removeFromLeft(12);
    g.setColour(dim);
    if (statusMessage.isNotEmpty())
    {
        // Just text, in the pink the messages at the top are filled with.
        g.setFont(Palette::fs(12.0f));
        g.setColour(Palette::toolButton);
        // In the middle of the window, or further right where the texts on the left reach there; the shortcuts get what remains.
        const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), statusMessage) + 4;
        auto message = juce::Rectangle<int>(juce::jmax(area.getX(), (getWidth() - w) / 2), area.getY(), w, statusH)
                           .getIntersection(area);
        g.drawText(statusMessage, message, juce::Justification::centredLeft);
        area.setLeft(juce::jmin(area.getRight(), message.getRight() + 12));
        g.setColour(dim);   // (back to the normal status colour for the text drawn below)
    }
    g.drawText("Space play   R rec   T track   I instrument   E effects   J find line   Enter edit   D copy   S split   Del   Ctrl+Z undo   Ctrl+S save",
               area, juce::Justification::centredRight);
}
