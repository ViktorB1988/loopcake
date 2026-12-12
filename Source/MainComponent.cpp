#include "MainComponent.h"
#include "ArpPanel.h"
#include "EnvPanel.h"
#include <map>

namespace
{
    const juce::Colour bg      { 0xff2b1f38 };
    const juce::Colour text    { 0xfffbeef8 };
    const juce::Colour dim     { 0xffb9a3c4 };
    const juce::Colour track   { 0xff473659 };
    const juce::Colour accent  { 0xffff85bd };
    const juce::Colour recRed  { 0xffd9453f };

    constexpr int topBarH = 52, statusH = 22, menuH = 26;
    constexpr double countInBeats = 3.0;
}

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
    for (auto* b : { &playButton, &recButton, &clickButton, &quantizeButton })
    {
        b->setLookAndFeel(&flatLook);
        b->setWantsKeyboardFocus(false);
        b->setMouseClickGrabsKeyboardFocus(false);
        b->setColour(juce::TextButton::buttonColourId, track);
        b->setColour(juce::TextButton::textColourOffId, text);
        b->setColour(juce::TextButton::textColourOnId, text);
        addAndMakeVisible(b);
    }
    playButton.onClick  = [this] { togglePlay(); };
    recButton.onClick   = [this] { toggleRecord(); };
    clickButton.onClick = [this] { sequencer.setMetronome(!sequencer.isMetronomeOn()); };
    quantizeButton.onClick = [this] { quantizeRec = !quantizeRec; updateQuantizeButton(); };
    quantizeButton.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.4f));
    keyButton.setLookAndFeel(&flatLook);
    keyButton.setWantsKeyboardFocus(false);
    keyButton.setMouseClickGrabsKeyboardFocus(false);
    keyButton.setColour(juce::TextButton::buttonColourId, track);
    keyButton.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.4f));
    keyButton.setColour(juce::TextButton::textColourOffId, text);
    keyButton.setColour(juce::TextButton::textColourOnId, text);
    keyButton.setTooltip("Key lock: notes you play are moved into the chosen key");
    keyButton.onClick = [this] { showKeyLockMenu(); };
    addAndMakeVisible(keyButton);
    for (auto& h : keyHeld) h = -1;
    chordButton.setLookAndFeel(&flatLook);
    chordButton.setWantsKeyboardFocus(false);
    chordButton.setMouseClickGrabsKeyboardFocus(false);
    chordButton.setColour(juce::TextButton::buttonColourId, track);
    chordButton.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.4f));
    chordButton.setColour(juce::TextButton::textColourOffId, text);
    chordButton.setColour(juce::TextButton::textColourOnId, text);
    chordButton.setTooltip("Chord mode: one key plays a chord in the key of the active track  [H]");
    chordButton.onClick = [this] { toggleChordMode(); };
    addAndMakeVisible(chordButton);
    quantizeButton.setTooltip("Snap recorded notes to the grid (grid: Transport menu)");
    updateQuantizeButton();
    recButton.setColour(juce::TextButton::buttonOnColourId, recRed);
    clickButton.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.4f));
    clickButton.setTooltip("Metronome  [M]  (speed: Transport menu)");
    playButton.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.4f));
    playButton.setTooltip("Play / stop  [Space]");
    recButton.setTooltip("Record  [R]");

    auto styleSlider = [this](juce::Slider& s, juce::Slider::SliderStyle style)
    {
        s.setSliderStyle(style);
        s.setWantsKeyboardFocus(false);
        s.setMouseClickGrabsKeyboardFocus(false);
        s.setColour(juce::Slider::trackColourId, accent);
        s.setColour(juce::Slider::backgroundColourId, track);
        s.setColour(juce::Slider::thumbColourId, text);
        addAndMakeVisible(s);
    };

    styleSlider(bpmSlider, juce::Slider::LinearBar);
    bpmSlider.setRange(40.0, 240.0, 1.0);
    bpmSlider.setValue(song.bpm, juce::dontSendNotification);
    bpmSlider.setTextValueSuffix(" bpm");
    bpmSlider.setComponentID("tempo");
    bpmSlider.setLookAndFeel(&flatLook);
    bpmSlider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);   // the look-and-feel draws the number itself
    bpmSlider.setColour(juce::Slider::textBoxTextColourId, text);
    bpmSlider.onValueChange = [this]
    {
        const double beat = sequencer.getPositionBeats();   // keep the playhead on the same beat
        song.bpm = bpmSlider.getValue();
        publishSong("bpm");
        sequencer.setPositionBeats(beat);
    };

    positionLabel.setColour(juce::Label::textColourId, text);
    positionLabel.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
    positionLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(positionLabel);

    timeline.onSeek = [this](double beat) { seek(beat); };
    timeline.onOpenClip = [this]
    {
        openPianoRoll();   // the piano roll is closed only by Esc or its X button
    };
    timeline.onSelect = [this](int t, int clip)
    {
        // Remember what the roll showed before this click (a double-click is two quick selects).
        const auto now = juce::Time::getMillisecondCounter();
        if (now - lastSelectMs > 600)
        {
            clickRollTrack = pianoRollOpen ? pianoRoll.getTrack() : -1;
            clickRollClip  = pianoRollOpen ? pianoRoll.getClip()  : -1;
        }
        lastSelectMs = now;
        tabs.notesEnabled = clip >= 0 || pianoRollOpen || defaultClipFor(t) >= 0;
        tabs.repaint();
        if (!trackActive)
        {
            trackActive = true;   // clicking a track highlights it again
            syncEngines();
        }
        setArmedTrack(t);
        if (pianoRollOpen && clip >= 0)
            pianoRoll.setClip(t, clip);
        else if (pianoRollOpen)
            showNotesForTrack(t);   // a track was selected: its notes fill the Notes area right away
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
        song.tracks[(size_t) t].volume = volume;
        syncEngines();
        recordEdit("vol" + juce::String(t));
    };
    timeline.onSetAutomation = [this](int t, std::vector<AutoPoint> pts)
    {
        song.tracks[(size_t) t].volumeAuto = std::move(pts);
        publishSong("auto" + juce::String(t));   // the audio thread reads the line from the song
        timeline.repaint();
    };
    timeline.onOpenArp = [this](int t, juce::Rectangle<int> area)
    {
        if (t < 0 || t >= (int) song.tracks.size())
            return;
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
    timeline.onOpenEnv = [this](int t, juce::Rectangle<int> area)
    {
        if (t < 0 || t >= (int) song.tracks.size())
            return;
        auto panel = std::make_unique<EnvPanel>(song.tracks[(size_t) t].env,
                                                instrumentDefaultEnv(song.tracks[(size_t) t].instrument, song.tracks[(size_t) t].resonance),
                                                instrumentHasEnvelope(song.tracks[(size_t) t].instrument));
        panel->onChange = [this, t](const Env& e)
        {
            if (t < (int) song.tracks.size())
            {
                song.tracks[(size_t) t].env = e;
                syncEngines();
                publishSong("env" + juce::String(t));
                timeline.repaint();
            }
        };
        juce::CallOutBox::launchAsynchronously(std::move(panel), area, this);
    };
    timeline.onMoveClips = [this](std::vector<std::pair<int, int>> sel, double delta)
    {
        if (tracksLocked())
            return;
        for (const auto& p : sel)
            if (p.first >= 0 && p.first < (int) song.tracks.size() && p.second >= 0 && p.second < (int) song.tracks[(size_t) p.first].clips.size())
            {
                auto& c = song.tracks[(size_t) p.first].clips[(size_t) p.second];
                c.start = juce::jmax(0.0, c.start + delta);
            }
        publishSong();   // clip numbers stay the same, so the highlight stays
        if (pianoRollOpen)
            pianoRoll.setClip(pianoRoll.getTrack(), pianoRoll.getClip());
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
        if (tracksLocked() || t < 0 || t >= (int) song.tracks.size() || semitones == 0)
            return;
        for (auto& c : song.tracks[(size_t) t].clips)
            for (auto& n : c.notes)
                n.pitch = juce::jlimit(0, 127, n.pitch + semitones);
        publishSong();
        if (pianoRollOpen && pianoRoll.getTrack() == t)
            pianoRoll.setClip(pianoRoll.getTrack(), pianoRoll.getClip());   // reload the notes
        timeline.repaint();
    };
    timeline.onPickInstrument = [this](int t) { openInstrumentPicker(t); };
    timeline.onPickEffect = [this](int t) { showEffectsPopup(t); };
    timeline.onMoveClip = [this](int from, int clip, int to, double start) { moveClip(from, clip, to, start); };
    timeline.onRenameTrack = [this](int t, const juce::String& name)
    {
        if (t >= 0 && t < (int) song.tracks.size())
        {
            song.tracks[(size_t) t].name = name.toStdString();
            recordEdit();
        }
    };
    addAndMakeVisible(timeline);

    pianoRoll.onChanged = [this] { publishSong(); };
    pianoRoll.onAudition = [this](int pitch, bool on)
    {
        if (sequencer.isRecording())
            return;   // never let previews end up in a take
        if (on && pianoRoll.getTrack() >= 0 && pianoRoll.getTrack() < (int) song.tracks.size() && pianoRoll.getTrack() != armedTrack)
            setArmedTrack(pianoRoll.getTrack());   // the preview sounds on the piano roll's own track (instrument and arpeggiator)
        sequencer.addLiveMidi(on ? juce::MidiMessage::noteOn(1, pitch, 0.7f) : juce::MidiMessage::noteOff(1, pitch));
    };
    pianoRoll.onOpenArp = [this](int t, juce::Rectangle<int> area) { timeline.onOpenArp(t, area); };
    addChildComponent(pianoRoll);

    fxPanel.onAdd = [this](int t) { openEffectPicker(t, false); };
    fxPanel.onRemove = [this](int t, int slot)
    {
        auto& fx = song.tracks[(size_t) t].effects;
        if (slot >= 0 && slot < (int) fx.size())
        {
            captureVstStates();   // slots after this one shift down and reload from their saved state
            closePluginWindows();
            fx.erase(fx.begin() + slot);
            recordEdit();
            syncEffects();
            fxPanel.repaint();
        }
    };
    fxPanel.onToggleBypass = [this](int t, int slot)
    {
        auto& fx = song.tracks[(size_t) t].effects;
        if (slot >= 0 && slot < (int) fx.size())
        {
            fx[(size_t) slot].bypass = !fx[(size_t) slot].bypass;
            recordEdit();
            syncEffects();
            fxPanel.repaint();
        }
    };
    fxPanel.onParam = [this](int t, int slot, int param, float value)
    {
        auto& fx = song.tracks[(size_t) t].effects;
        if (slot >= 0 && slot < (int) fx.size())
        {
            fx[(size_t) slot].p[param] = value;
            recordEdit("fx" + juce::String(t * 100 + slot * 10 + param));
            syncEffects();
            fxPanel.repaint();
        }
    };
    addChildComponent(fxPanel);

    tabs.onSelect = [this](int tab)
    {
        if (tab == 0 && !pianoRollOpen) openPianoRoll();
        else if (tab == 1 && !mixerOpen) toggleMixer();
    };
    tabs.onClose = [this]
    {
        if (pianoRollOpen)  closePianoRoll();
        else if (mixerOpen) toggleMixer();
    };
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
    mixer.onSelectTrack = [this](int t) { setArmedTrack(t); };
    mixer.onOpenEffects = [this](int t)
    {
        showEffectsPopup(t);
    };
    addChildComponent(mixer);
    dial.onSeek = [this](double beat) { if (!sequencer.isRecording()) sequencer.setPositionBeats(beat); };
    addAndMakeVisible(dial);
    tabs.onDragStart = [this] { bottomHAtDragStart = bottomH; };
    tabs.onDrag = [this](int dy) { bottomH = bottomHAtDragStart - dy; resized(); };
    addChildComponent(tabs);

    getLookAndFeel().setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff3a2c4a));
    getLookAndFeel().setColour(juce::PopupMenu::textColourId, text);
    getLookAndFeel().setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.darker(0.4f));
    getLookAndFeel().setColour(juce::PopupMenu::highlightedTextColourId, text);
    getLookAndFeel().setColour(juce::PopupMenu::headerTextColourId, dim);
    for (auto* laf : { &flatLook })
    {
        laf->setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff3a2c4a));
        laf->setColour(juce::PopupMenu::textColourId, text);
        laf->setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.darker(0.4f));
        laf->setColour(juce::PopupMenu::highlightedTextColourId, text);
        laf->setColour(juce::PopupMenu::headerTextColourId, dim);
    }
    flatLook.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff473659));
    flatLook.setColour(juce::TextButton::textColourOffId, text);
    flatLook.setColour(juce::AlertWindow::backgroundColourId, juce::Colour(0xff2b1f38));
    flatLook.setColour(juce::AlertWindow::textColourId, text);
    flatLook.setColour(juce::AlertWindow::outlineColourId, juce::Colour(0xff473659));
    juce::LookAndFeel::setDefaultLookAndFeel(&flatLook);   // dialogs use the app's look too
    menuBar.setLookAndFeel(&flatLook);
    menuBar.setWantsKeyboardFocus(false);
    addAndMakeVisible(menuBar);

    fxPanel.onOpenPlugin = [this](int t, int slot)
    {
        if (t >= 0 && t < (int) song.tracks.size() && slot >= 0 && slot < (int) song.tracks[(size_t) t].effects.size())
            openPluginWindow(sequencer.getEffectPlugin(t, slot), "f" + juce::String(t) + "." + juce::String(slot),
                             juce::String(song.tracks[(size_t) t].effects[(size_t) slot].vstName) + " - " + juce::String(song.tracks[(size_t) t].name));
    };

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

    syncEngines();
    restoreLastSession();
    loadSettings();
    rescanInputs();
    startTimerHz(30);
}

MainComponent::~MainComponent()
{
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    saveSettingsIfChanged();
    deviceManager.removeChangeListener(&audioSaver);
    stopTimer();
    closePluginWindows();
    for (auto* b : { &playButton, &recButton, &clickButton, &quantizeButton, &chordButton, &keyButton })
        b->setLookAndFeel(nullptr);
    bpmSlider.setLookAndFeel(nullptr);
    menuBar.setLookAndFeel(nullptr);
    for (auto& in : inputs)
        in->stop();
    deviceManager.removeAudioCallback(&player);
    player.setSource(nullptr);
}

// ---------------------------------------------------------------- MIDI input

void MainComponent::rescanInputs()
{
    auto available = juce::MidiInput::getAvailableDevices();
    bool changed = false;

    for (auto it = inputs.begin(); it != inputs.end();)
    {
        const auto id = (*it)->getIdentifier();
        const bool still = std::any_of(available.begin(), available.end(),
                                       [&](const juce::MidiDeviceInfo& d) { return d.identifier == id; })
                           && !disabledMidi.contains(id);
        if (still) { ++it; }
        else       { (*it)->stop(); it = inputs.erase(it); changed = true; }
    }

    for (auto& info : available)
    {
        const bool open = std::any_of(inputs.begin(), inputs.end(),
                                      [&](const auto& in) { return in->getIdentifier() == info.identifier; });
        if (open || disabledMidi.contains(info.identifier)) continue;
        if (auto in = juce::MidiInput::openDevice(info.identifier, this))
        {
            in->start();
            inputs.push_back(std::move(in));
            changed = true;
        }
    }

    if (changed || deviceNames.isEmpty())
    {
        juce::StringArray names;
        for (auto& in : inputs)
            names.add(in->getName());
        deviceNames = names.isEmpty() ? juce::String("none") : names.joinIntoString(", ");
        repaint();
    }
}

void MainComponent::handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& m)
{
    if (m.isSysEx())
        return;

    const juce::String device = source != nullptr ? source->getIdentifier() : juce::String();
    const bool control = m.isController() || m.isNoteOnOrOff();
    const bool listening = learningAction.load() >= 0 || monitorMidi.load();

    // Control changes, and notes that are bound to an action (or being learned), go to the message thread
    // instead of the instrument. Everything else plays as before.
    if (control && (m.isController() || listening || isBoundMessage(device, m)))
    {
        const juce::String name = source != nullptr ? source->getName() : juce::String();
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this), device, name, m]
        {
            if (safe != nullptr)
                safe->processControlMessage(device, name, m);
        });
        if (m.isController() || learningAction.load() >= 0 || isBoundMessage(device, m))
            return;
    }
    // Key lock: move the note into the chosen key (the key-up finds the same note again).
    juce::MidiMessage msg = m;
    if (const int mask = keyLockMask.load(); mask != 0 && (m.isNoteOn() || m.isNoteOff()))
    {
        const int key = m.getNoteNumber();
        int sounding = key;
        if (m.isNoteOn())
        {
            for (int d = 0; d <= 6; ++d)
            {
                const int down = key - d, up = key + d;
                if (down >= 0 && ((mask >> (down % 12)) & 1)) { sounding = down; break; }
                if (up <= 127 && ((mask >> (up % 12)) & 1))   { sounding = up; break; }
            }
            keyHeld[key] = sounding;
        }
        else if (keyHeld[key] >= 0)
        {
            sounding = keyHeld[key];
            keyHeld[key] = -1;
        }
        if (sounding != key)
            msg = m.isNoteOn() ? juce::MidiMessage::noteOn(m.getChannel(), sounding, m.getVelocity())
                               : juce::MidiMessage::noteOff(m.getChannel(), sounding, m.getVelocity());
    }

    if (msg.isNoteOn() && chordMode.load())
    {
        const int root = msg.getNoteNumber(), mask = chordScaleMask.load();
        auto next = [&](int from, int lo, int hi)   // first scale note lo..hi semitones above 'from'
        {
            for (int d = lo; d <= hi; ++d)
                if ((mask >> ((from + d) % 12)) & 1) return from + d;
            return -1;
        };
        int third = next(root, 3, 4);   if (third < 0) third = root + 4;
        int fifth = next(third, 3, 4);  if (fifth < 0) fifth = third + 3;
        int sev = next(fifth, 3, 4);    if (sev < 0) sev = fifth + 3;
        std::vector<int> notes { root };
        for (int p : { third, fifth, sev })
            if (p <= 127) notes.push_back(p);
        {
            const juce::ScopedLock lock(chordLock);
            if (! chordHeld[root].empty())   // key pressed again without release: end the old chord first
                for (int p : chordHeld[root])
                    sequencer.addLiveMidi(juce::MidiMessage::noteOff(msg.getChannel(), p));
            chordHeld[root] = notes;
        }
        for (int p : notes)
            sequencer.addLiveMidi(juce::MidiMessage::noteOn(msg.getChannel(), p, msg.getVelocity()));
        return;
    }
    if (msg.isNoteOff())
    {
        std::vector<int> notes;
        {
            const juce::ScopedLock lock(chordLock);
            notes.swap(chordHeld[msg.getNoteNumber()]);
        }
        if (! notes.empty())
        {
            for (int p : notes)
                sequencer.addLiveMidi(juce::MidiMessage::noteOff(msg.getChannel(), p));
            return;
        }
    }
    sequencer.addLiveMidi(msg);
}

bool MainComponent::isBoundMessage(const juce::String& device, const juce::MidiMessage& m) const
{
    const juce::ScopedLock lock(bindingLock);
    for (const auto& b : midiBindings)
        if (b.valid && b.device == device && b.channel == m.getChannel()
            && ((b.isNote && m.isNoteOnOrOff() && b.number == m.getNoteNumber())
                || (!b.isNote && m.isController() && b.number == m.getControllerNumber())))
            return true;
    return false;
}

void MainComponent::processControlMessage(const juce::String& device, const juce::String& deviceName, const juce::MidiMessage& m)
{
    if (monitorMidi.load())
    {
        lastMidiText = deviceName + ":  " + (m.isController() ? "CC " + juce::String(m.getControllerNumber()) + " = " + juce::String(m.getControllerValue())
                                                              : juce::String(m.isNoteOn() ? "Note on " : "Note off ") + juce::String(m.getNoteNumber()))
                       + "  (ch " + juce::String(m.getChannel()) + ")";
    }

    // Learning: the next control change or key press becomes the binding.
    if (const int learning = learningAction.load(); learning >= 0 && (m.isController() || m.isNoteOn()))
    {
        const bool note = m.isNoteOn();
        if (note && MidiLearn::isContinuous(learning))
        {
            if (learnRefresh) learnRefresh();   // a key can't drive a knob target: keep waiting
            return;
        }
        {
            const juce::ScopedLock lock(bindingLock);
            for (auto& b : midiBindings)   // one message drives one action only
                if (b.valid && b.device == device && b.channel == m.getChannel() && b.isNote == note
                    && b.number == (note ? m.getNoteNumber() : m.getControllerNumber()))
                    b.valid = false;
            midiBindings[learning] = { device, m.getChannel(), note, note ? m.getNoteNumber() : m.getControllerNumber(), true };
        }
        learningAction = -1;
        saveMidiMap();
        if (learnRefresh) learnRefresh();
        return;
    }

    if (learnRefresh)
        learnRefresh();

    for (int a = 0; a < MidiLearn::numActions; ++a)
    {
        MidiBinding b;
        {
            const juce::ScopedLock lock(bindingLock);
            b = midiBindings[a];
        }
        if (!b.valid || b.device != device || b.channel != m.getChannel())
            continue;

        if (!b.isNote && m.isController() && b.number == m.getControllerNumber())
        {
            if (MidiLearn::isContinuous(a))
                applyContinuous(a, (float) m.getControllerValue() / 127.0f);
            else
            {
                const bool down = m.getControllerValue() >= 64;
                if (down && !triggerDown[a])
                    fireTrigger(a);
                triggerDown[a] = down;
            }
        }
        else if (b.isNote && m.isNoteOn() && b.number == m.getNoteNumber() && !MidiLearn::isContinuous(a))
        {
            fireTrigger(a);
        }
    }
}

void MainComponent::applyContinuous(int action, float v)
{
    if (armedTrack < 0 || armedTrack >= (int) song.tracks.size())
        return;
    auto& tr = song.tracks[(size_t) armedTrack];
    switch (action)
    {
        case MidiLearn::cutoff:    tr.cutoff = v;               break;
        case MidiLearn::resonance: tr.resonance = v;            break;
        case MidiLearn::volume:    tr.volume = v;               break;
        case MidiLearn::pan:       tr.pan = std::abs(v - 0.5f) < 0.03f ? 0.0f : v * 2.0f - 1.0f; break;
        case MidiLearn::tempo:
            if (!sequencer.isPlaying())
                bpmSlider.setValue(40.0 + v * 200.0, juce::sendNotificationSync);
            return;
        default: return;
    }
    syncEngines();
    recordEdit("midi" + juce::String(armedTrack * 10 + action));
}

void MainComponent::fireTrigger(int action)
{
    switch (action)
    {
        case MidiLearn::playStop:      togglePlay(); break;
        case MidiLearn::record:        toggleRecord(); break;
        case MidiLearn::rewind:        seek(0.0); timeline.scrollToPlayhead(); break;
        case MidiLearn::metronome:     sequencer.setMetronome(!sequencer.isMetronomeOn()); break;
        case MidiLearn::nextTrack:     setArmedTrack(juce::jmin((int) song.tracks.size() - 1, armedTrack + 1)); break;
        case MidiLearn::previousTrack: setArmedTrack(juce::jmax(0, armedTrack - 1)); break;
        default: break;
    }
}

void MainComponent::loadMidiMap()
{
    const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/midi_map.txt");
    if (!file.existsAsFile())
        return;
    juce::StringArray lines;
    lines.addLines(file.loadFileAsString());
    const juce::ScopedLock lock(bindingLock);
    for (const auto& line : lines)
    {
        const auto f = juce::StringArray::fromTokens(line, "\t", "");
        if (f.size() != 5)
            continue;
        const int a = f[0].getIntValue();
        if (a < 0 || a >= MidiLearn::numActions)
            continue;
        midiBindings[a] = { f[1], juce::jlimit(1, 16, f[2].getIntValue()), f[3] == "note", f[4].getIntValue(), true };
    }
}

void MainComponent::saveMidiMap() const
{
    juce::StringArray lines;
    {
        const juce::ScopedLock lock(bindingLock);
        for (int a = 0; a < MidiLearn::numActions; ++a)
            if (midiBindings[a].valid)
                lines.add(juce::String(a) + "\t" + midiBindings[a].device + "\t" + juce::String(midiBindings[a].channel) + "\t"
                          + (midiBindings[a].isNote ? "note" : "cc") + "\t" + juce::String(midiBindings[a].number));
    }
    const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/midi_map.txt");
    file.getParentDirectory().createDirectory();
    file.replaceWithText(lines.joinIntoString("\n"));
}

void MainComponent::openMidiLearn()
{
    auto* content = new MidiLearnComponent();
    juce::Component::SafePointer<MidiLearnComponent> dialog(content);
    juce::Component::SafePointer<MainComponent> self(this);

    auto refresh = [self, dialog]
    {
        if (self == nullptr || dialog == nullptr)
            return;
        MidiBinding copy[MidiLearn::numActions];
        {
            const juce::ScopedLock lock(self->bindingLock);
            for (int a = 0; a < MidiLearn::numActions; ++a)
                copy[a] = self->midiBindings[a];
        }
        dialog->update(copy, self->learningAction.load(), self->lastMidiText);
    };

    content->onLearn = [self, refresh](int a)
    {
        if (self == nullptr)
            return;
        self->learningAction = self->learningAction.load() == a ? -1 : a;
        refresh();
    };
    content->onClear = [self, refresh](int a)
    {
        if (self == nullptr)
            return;
        {
            const juce::ScopedLock lock(self->bindingLock);
            self->midiBindings[a].valid = false;
        }
        self->saveMidiMap();
        refresh();
    };
    content->onClosed = [self]
    {
        if (self == nullptr)
            return;
        self->learningAction = -1;
        self->monitorMidi = false;
        self->learnRefresh = nullptr;
    };

    monitorMidi = true;
    learnRefresh = refresh;
    refresh();

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(content);
    options.dialogTitle = "MIDI learn";
    options.dialogBackgroundColour = juce::Colour(0xff30243f);
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

// ---------------------------------------------------------------- transport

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

// ---------------------------------------------------------------- projects

juce::File MainComponent::dataDir()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW");
}

juce::String MainComponent::projectTitle() const
{
    const auto name = currentFile == juce::File() ? juce::String("Untitled") : currentFile.getFileNameWithoutExtension();
    return name + (dirty ? " *" : "") + " - Loopcake";
}

bool MainComponent::writeProject(const juce::File& f)
{
    captureVstStates();
    f.getParentDirectory().createDirectory();
    return f.replaceWithText(ProjectFile::toJson(song));
}

void MainComponent::applyProject(Song s)
{
    sequencer.setPlaying(false);
    sequencer.setRecording(false);
    finalizePending = false;
    recBuffer.clear();
    closePluginWindows();
    for (auto& id : loadedInstrId)
        id.clear();   // a new project: instantiate its plugins afresh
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

    sequencer.setSong(std::make_shared<const Song>(song));
    sequencer.setPositionBeats(0.0);

    bpmSlider.setValue(song.bpm, juce::dontSendNotification);
    armedTrack = 0;
    trackActive = true;
    timeline.armedTrack = 0;
    sequencer.setArmedTrack(0);
    syncEngines();
    resetHistory();
    timeline.resetView();
}

void MainComponent::mouseDown(const juce::MouseEvent& e)
{
    // Receives clicks from all children. A click outside the open instrument list closes it.
    if (picker.isVisible())
    {
        if (pickerJustOpened)
            return;   // the same click opened it
        if (!picker.getBounds().contains(e.getEventRelativeTo(this).getPosition()))
            picker.close();
        return;
    }
    if (fxOpen && !fxJustOpened && !fxPanel.getBounds().contains(e.getEventRelativeTo(this).getPosition()))
        closeEffectsPopup();
    if (dynamic_cast<juce::TextEditor*>(e.eventComponent) == nullptr)   // keep the cursor in text fields
        grabKeyboardFocus();
}

bool MainComponent::readProject(const juce::File& f)
{
    Song s;
    if (!f.existsAsFile() || !ProjectFile::fromJson(f.loadFileAsString(), s))
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Cannot open project",
                                               "\"" + f.getFileName() + "\" is not a valid project file.");
        return false;
    }
    applyProject(std::move(s));
    return true;
}

// Remember which project to reopen on launch; the autosave backup is obsolete once a real file is saved.
void MainComponent::rememberProject(const juce::File& f)
{
    dataDir().createDirectory();   // replaceWithText does not create missing folders
    lastProjectFile().replaceWithText(f.getFullPathName());
    autosaveFile().deleteFile();
}

bool MainComponent::doSave(const juce::File& f)
{
    if (!writeProject(f))
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Cannot save project",
                                               "Writing \"" + f.getFullPathName() + "\" failed.");
        return false;
    }
    currentFile = f;
    dirty = false;
    rememberProject(f);
    return true;
}

void MainComponent::saveProject(bool saveAs, std::function<void()> then)
{
    if (!saveAs && currentFile != juce::File())
    {
        if (doSave(currentFile) && then)
            then();
        return;
    }

    const auto start = currentFile != juce::File()
        ? currentFile
        : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Untitled.dawproj");
    chooser = std::make_unique<juce::FileChooser>("Save project", start, "*.dawproj");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this, then](const juce::FileChooser& fc)
                         {
                             auto f = fc.getResult();
                             if (f == juce::File())
                                 return;
                             if (doSave(f.withFileExtension("dawproj")) && then)
                                 then();
                         });
}

void MainComponent::confirmDiscard(std::function<void()> proceed)
{
    if (!dirty)
    {
        proceed();
        return;
    }

    juce::AlertWindow::showYesNoCancelBox(
        juce::MessageBoxIconType::QuestionIcon, "Unsaved changes",
        "Save changes to \"" + (currentFile == juce::File() ? juce::String("Untitled") : currentFile.getFileNameWithoutExtension()) + "\"?",
        "Save", "Don't save", "Cancel", this,
        juce::ModalCallbackFunction::create([this, proceed](int result)
        {
            if (result == 1)      saveProject(false, proceed);
            else if (result == 2) proceed();
        }));
}

void MainComponent::openProject()
{
    confirmDiscard([this]
    {
        chooser = std::make_unique<juce::FileChooser>("Open project", currentFile != juce::File()
                                                          ? currentFile
                                                          : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
                                                      "*.dawproj");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [this](const juce::FileChooser& fc)
                             {
                                 const auto f = fc.getResult();
                                 if (f == juce::File() || !readProject(f))
                                     return;
                                 currentFile = f;
                                 dirty = false;
                                 rememberProject(f);
                             });
    });
}

// ---------------------------------------------------------------- export

double MainComponent::songEndBeat() const
{
    double end = 0.0;
    for (const auto& tr : song.tracks)
        for (const auto& cl : tr.clips)
            end = juce::jmax(end, cl.start + cl.length);
    return end;
}

bool MainComponent::writeMidiFile(const juce::File& f) const
{
    constexpr int ticksPerBeat = 480;
    juce::MidiFile file;
    file.setTicksPerQuarterNote(ticksPerBeat);

    // Track 0: tempo and time signature.
    juce::MidiMessageSequence conductor;
    conductor.addEvent(juce::MidiMessage::tempoMetaEvent((int) std::round(60000000.0 / song.bpm)), 0.0);
    conductor.addEvent(juce::MidiMessage::timeSignatureMetaEvent(4, 4), 0.0);
    conductor.updateMatchedPairs();
    file.addTrack(conductor);

    for (int t = 0; t < (int) song.tracks.size(); ++t)
    {
        const auto& tr = song.tracks[(size_t) t];
        const int channel = tr.instrument == Instrument::drums ? 10 : 1 + (t % 9);   // channel 10 is the drum channel in General MIDI

        juce::MidiMessageSequence seq;
        seq.addEvent(juce::MidiMessage::textMetaEvent(3, juce::String(tr.name)), 0.0);
        for (const auto& cl : tr.clips)
            forEachClipNote(cl, [&](double start, double length, const Note& n)
            {
                seq.addEvent(juce::MidiMessage::noteOn(channel, n.pitch, n.velocity), std::round(start * ticksPerBeat));
                seq.addEvent(juce::MidiMessage::noteOff(channel, n.pitch), std::round((start + length) * ticksPerBeat));
            });
        seq.updateMatchedPairs();
        file.addTrack(seq);
    }

    f.deleteFile();
    juce::FileOutputStream out(f);
    return out.openedOk() && file.writeTo(out, 1);   // type 1: several tracks played together
}

bool MainComponent::renderWavFile(const juce::File& f)
{
    const double sr = sequencer.getSampleRate();
    const double endBeat = songEndBeat();
    if (endBeat <= 0.0 || sr <= 0.0)
        return false;

    // Render offline with the live engine (so instruments, plugins and effects sound exactly as played):
    // the audio device is detached for the duration, then everything is put back.
    const bool metronomeWas = sequencer.isMetronomeOn();
    const double positionWas = sequencer.getPositionBeats();
    sequencer.setPlaying(false);
    sequencer.setRecording(false);
    deviceManager.removeAudioCallback(&player);
    sequencer.setMetronome(false);
    sequencer.setCountInEnd(-1.0e9);
    sequencer.setPositionBeats(0.0);
    sequencer.setPlaying(true);

    const double seconds = endBeat * 60.0 / song.bpm + 3.0;   // plus a tail for reverbs, delays and releases
    const juce::int64 total = (juce::int64) (seconds * sr);

    f.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream(f.createOutputStream());
    bool ok = false;
    if (stream != nullptr)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), sr, 2, 24, {}, 0));
        if (writer != nullptr)
        {
            stream.release();   // the writer owns the stream now
            juce::AudioBuffer<float> block(2, 512);
            juce::AudioSourceChannelInfo info(&block, 0, 512);
            ok = true;
            for (juce::int64 done = 0; done < total; done += 512)
            {
                block.clear();
                sequencer.getNextAudioBlock(info);
                for (int c = 0; c < 2; ++c)
                {
                    auto* d = block.getWritePointer(c);
                    for (int i = 0; i < 512; ++i)
                        d[i] = juce::jlimit(-1.0f, 1.0f, d[i]);
                }
                if (!writer->writeFromAudioSampleBuffer(block, 0, 512))
                {
                    ok = false;
                    break;
                }
            }
        }
    }

    sequencer.setPlaying(false);
    sequencer.setPositionBeats(positionWas);
    sequencer.setMetronome(metronomeWas);
    sequencer.setSong(std::make_shared<const Song>(song));   // forces a clean note release
    deviceManager.addAudioCallback(&player);
    return ok;
}

juce::String MainComponent::settingsSnapshot() const
{
    juce::String v;
    for (int x : { sequencer.isMetronomeOn() ? 1 : 0, countIn ? 1 : 0, quantizeRec ? 1 : 0, quantizeIndex, mixerOpen ? 1 : 0, pianoRoll.getSnapIndex(), pianoRoll.getCloseGap() ? 1 : 0, pianoRoll.getAskedAboutGap() ? 1 : 0, armedTrack, bottomH, (int) (sequencer.getClickStep() * 100), keyLockIndex })
        v << x << ",";
    return v;
}

void MainComponent::loadSettings()
{
    const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/settings.xml");
    if (auto xml = juce::XmlDocument::parse(file))
    {
        sequencer.setMetronome(xml->getBoolAttribute("metronome", true));
        countIn = xml->getBoolAttribute("countIn", false);
        quantizeRec = xml->getBoolAttribute("quantizeRec", false);
        sequencer.setClickStep(xml->getDoubleAttribute("clickStep", 1.0));
        setKeyLock(juce::jlimit(-1, 23, xml->getIntAttribute("keyLock", -1)));
        quantizeIndex = juce::jlimit(0, 3, xml->getIntAttribute("quantizeGrid", 2));
        pianoRoll.setSnapIndex(xml->getIntAttribute("pianoSnap", 2));
        pianoRoll.setCloseGap(xml->getBoolAttribute("closeGap", false));
        pianoRoll.setAskedAboutGap(xml->getBoolAttribute("gapAsked", false));   // the Ripple question is only ever asked once
        bottomH = juce::jlimit(150, 900, xml->getIntAttribute("bottomHeight", 280));
        updateQuantizeButton();
        if (xml->getBoolAttribute("mixerOpen", false) != mixerOpen)
            toggleMixer();
        if (!song.tracks.empty())
            setArmedTrack(juce::jlimit(0, (int) song.tracks.size() - 1, xml->getIntAttribute("armedTrack", armedTrack)));   // the active track survives restarts
    }
    lastSettings = settingsSnapshot();
}

void MainComponent::saveSettingsIfChanged()
{
    const auto now = settingsSnapshot();
    if (now == lastSettings)
        return;
    lastSettings = now;

    juce::XmlElement xml("Settings");
    xml.setAttribute("metronome", sequencer.isMetronomeOn());
    xml.setAttribute("countIn", countIn);
    xml.setAttribute("quantizeRec", quantizeRec);
    xml.setAttribute("clickStep", sequencer.getClickStep());
    xml.setAttribute("keyLock", keyLockIndex);
    xml.setAttribute("quantizeGrid", quantizeIndex);
    xml.setAttribute("pianoSnap", pianoRoll.getSnapIndex());
    xml.setAttribute("closeGap", pianoRoll.getCloseGap());
    xml.setAttribute("armedTrack", armedTrack);
    xml.setAttribute("gapAsked", pianoRoll.getAskedAboutGap());
    xml.setAttribute("mixerOpen", mixerOpen);
    xml.setAttribute("bottomHeight", bottomH);
    const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/settings.xml");
    file.getParentDirectory().createDirectory();
    xml.writeTo(file);
}

void MainComponent::saveAudioState()
{
    if (auto xml = deviceManager.createStateXml())
    {
        const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/audio.xml");
        file.getParentDirectory().createDirectory();
        xml->writeTo(file);
    }
}

void MainComponent::loadMidiSettings()
{
    const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/midi_disabled.txt");
    disabledMidi.clear();
    if (file.existsAsFile())
        disabledMidi.addLines(file.loadFileAsString());
    disabledMidi.removeEmptyStrings();
}

void MainComponent::saveMidiSettings() const
{
    const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/midi_disabled.txt");
    file.getParentDirectory().createDirectory();
    file.replaceWithText(disabledMidi.joinIntoString("\n"));
}

namespace
{
    // One checkbox per MIDI input device found right now.
    class MidiSettingsComponent : public juce::Component
    {
    public:
        MidiSettingsComponent(const juce::StringArray& disabled, std::function<void(const juce::String& id, bool enabled)> onChange)
        {
            const auto devices = juce::MidiInput::getAvailableDevices();
            for (const auto& d : devices)
            {
                auto* b = buttons.add(new juce::ToggleButton(d.name));
                b->setToggleState(!disabled.contains(d.identifier), juce::dontSendNotification);
                b->onClick = [b, id = d.identifier, onChange] { onChange(id, b->getToggleState()); };
                addAndMakeVisible(b);
            }
            info.setText(devices.isEmpty() ? "No MIDI input devices found. Plug in your keyboard and open this dialog again."
                                           : "Tick the devices that may play and record notes:", juce::dontSendNotification);
            info.setColour(juce::Label::textColourId, juce::Colour(0xfffbeef8));
            addAndMakeVisible(info);
            setSize(460, 90 + 34 * juce::jmax(1, devices.size()));
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced(18, 16);
            info.setBounds(r.removeFromTop(48));
            for (auto* b : buttons)
                b->setBounds(r.removeFromTop(34));
        }

    private:
        juce::Label info;
        juce::OwnedArray<juce::ToggleButton> buttons;
    };
}

void MainComponent::scanPlugins(bool full)
{
    if (pluginHost.isScanning())
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "VST3 scan", "A scan is already running. You will be told when it is finished.");
        return;
    }
    manualScan = true;
    pluginHost.startScan(full);
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "VST3 scan",
                                           juce::String(full ? "Full rescan: every plugin is checked again. " : "")
                                           + "Scanning the VST3 folders in the background. You can keep working; a message appears when it is done.");
}

void MainComponent::openMidiSettings()
{
    auto* content = new MidiSettingsComponent(disabledMidi, [safe = juce::Component::SafePointer<MainComponent>(this)](const juce::String& id, bool enabled)
    {
        if (safe == nullptr)
            return;
        if (enabled) safe->disabledMidi.removeString(id);
        else         safe->disabledMidi.addIfNotAlreadyThere(id);
        safe->saveMidiSettings();
        safe->rescanInputs();   // takes effect immediately
    });

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(content);
    options.dialogTitle = "MIDI input devices";
    options.dialogBackgroundColour = juce::Colour(0xff30243f);
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

void MainComponent::openAudioSettings()
{
    auto* selector = new juce::AudioDeviceSelectorComponent(deviceManager, 0, 0, 0, 2, false, false, true, false);
    selector->setSize(520, 330);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(selector);
    options.dialogTitle = "Audio settings";
    options.dialogBackgroundColour = juce::Colour(0xff30243f);
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

void MainComponent::exportMidi()
{
    if (songEndBeat() <= 0.0)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Export MIDI", "There is nothing to export yet. Record or draw some notes first.");
        return;
    }
    const auto base = currentFile != juce::File() ? currentFile.getFileNameWithoutExtension() : juce::String("Untitled");
    chooser = std::make_unique<juce::FileChooser>("Export MIDI file",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(base + ".mid"), "*.mid");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this](const juce::FileChooser& fc)
                         {
                             auto f = fc.getResult();
                             if (f == juce::File())
                                 return;
                             f = f.withFileExtension("mid");
                             if (!writeMidiFile(f))
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Export MIDI", "Could not write " + f.getFullPathName());
                         });
}

void MainComponent::exportWav()
{
    if (songEndBeat() <= 0.0)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Export WAV", "There is nothing to export yet. Record or draw some notes first.");
        return;
    }
    const auto base = currentFile != juce::File() ? currentFile.getFileNameWithoutExtension() : juce::String("Untitled");
    chooser = std::make_unique<juce::FileChooser>("Export WAV file",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(base + ".wav"), "*.wav");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this](const juce::FileChooser& fc)
                         {
                             auto f = fc.getResult();
                             if (f == juce::File())
                                 return;
                             f = f.withFileExtension("wav");
                             juce::MouseCursor::showWaitCursor();
                             const bool ok = renderWavFile(f);
                             juce::MouseCursor::hideWaitCursor();
                             juce::AlertWindow::showMessageBoxAsync(ok ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon,
                                                                    "Export WAV", ok ? "Exported to " + f.getFullPathName() : "Could not write " + f.getFullPathName());
                         });
}

void MainComponent::newProject()
{
    confirmDiscard([this]
    {
        applyProject(Song());
        currentFile = juce::File();
        dirty = false;
        lastProjectFile().deleteFile();
        autosaveFile().deleteFile();
    });
}

void MainComponent::requestQuit()
{
    confirmDiscard([]
    {
        autosaveFile().deleteFile();
        juce::JUCEApplication::quit();
    });
}

// On launch: recover the autosave backup if a previous run did not exit cleanly,
// otherwise reopen the last project.
void MainComponent::restoreLastSession()
{
    const juce::File last(lastProjectFile().loadFileAsString().trim());
    const bool haveLast = last.getFullPathName().isNotEmpty() && last.existsAsFile();

    if (autosaveFile().existsAsFile() && readProject(autosaveFile()))
    {
        currentFile = haveLast ? last : juce::File();
        dirty = true;
    }
    else if (haveLast && readProject(last))
    {
        currentFile = last;
        dirty = false;
    }
}

void MainComponent::togglePlay()
{
    if (sequencer.isPlaying())
        stopAll();
    else
        sequencer.setPlaying(true);
}

void MainComponent::toggleRecord()
{
    if (sequencer.isRecording())
        stopAll();
    else
        startRecording();
}

void MainComponent::startRecording()
{
    if (finalizePending || !trackActive)
        return;   // recording needs a highlighted track

    recBuffer.clear();
    sequencer.drainRecorded(recBuffer);
    recBuffer.clear();

    recTrack = armedTrack;
    recStartBeat = sequencer.getPositionBeats();
    heldAtRecStart.clear();   // a key that is already down when recording starts is recorded from the start
    for (int p = 0; p < 128; ++p)
        if (sequencer.isNoteHeld(p))
            heldAtRecStart.emplace_back(p, sequencer.lastVelocity(p) > 0.0f ? sequencer.lastVelocity(p) : 0.8f);
    if (countIn && !sequencer.isPlaying())
    {
        sequencer.setCountInEnd(recStartBeat);                     // three clicks, then recording
        sequencer.setPositionBeats(recStartBeat - countInBeats);
    }

    sequencer.setRecording(true);
    sequencer.setPlaying(true);
}

void MainComponent::stopAll()
{
    const bool wasRecording = sequencer.isRecording();
    recEndBeat = sequencer.getPositionBeats();
    sequencer.setPlaying(false);
    sequencer.setRecording(false);
    sequencer.setCountInEnd(-1.0e9);

    if (wasRecording)
    {
        // Give the audio thread a moment to hand over the last block's events.
        finalizePending = true;
        finalizeAtMs = juce::Time::getMillisecondCounterHiRes() + 150.0;
    }
}

// Turns the captured MIDI events into notes (absolute beats). Notes still held are closed at endBeat.
std::vector<Note> MainComponent::collectRecordedNotes(double endBeat) const
{
    const double spb = 60.0 / song.bpm * sequencer.getSampleRate();
    struct Held { double start; float velocity; };
    std::map<int, Held> held;
    std::vector<Note> notes;
    for (auto& [pitch, vel] : heldAtRecStart)
        held[pitch] = { recStartBeat, vel };

    for (auto& e : recBuffer)
    {
        const juce::MidiMessage m(e.data, 3);
        const double beat = (double) e.samplePos / spb;
        if (beat < recStartBeat)
        {
            // During the count-in: a key that is let go is not part of the take; one pressed now and still held starts at the take's start.
            if (m.isNoteOn())       held[m.getNoteNumber()] = { recStartBeat, m.getFloatVelocity() };
            else if (m.isNoteOff()) held.erase(m.getNoteNumber());
            continue;
        }

        if (m.isNoteOn())
        {
            held[m.getNoteNumber()] = { beat, m.getFloatVelocity() };
        }
        else if (m.isNoteOff())
        {
            auto it = held.find(m.getNoteNumber());
            if (it != held.end())
            {
                notes.push_back({ it->second.start, juce::jmax(0.0625, beat - it->second.start), it->first, it->second.velocity });
                held.erase(it);
            }
        }
    }
    for (auto& [pitch, h] : held)
        notes.push_back({ h.start, juce::jmax(0.0625, endBeat - h.start), pitch, h.velocity });
    return notes;
}

void MainComponent::updateQuantizeButton()
{
    static const char* names[] = { "1/4", "1/8", "1/16", "1/32" };
    quantizeButton.setButtonText(quantizeRec ? juce::String("Quantize ") + names[quantizeIndex] : juce::String("Quantize"));
    quantizeButton.setToggleState(quantizeRec, juce::dontSendNotification);
}

void MainComponent::finalizeRecording()
{
    finalizePending = false;
    sequencer.drainRecorded(recBuffer);

    auto notes = collectRecordedNotes(recEndBeat);   // absolute beats
    recBuffer.clear();

    if (quantizeRec)
    {
        static const double grids[] = { 1.0, 0.5, 0.25, 0.125 };
        const double g = grids[quantizeIndex];
        for (auto& n : notes)
        {
            n.start = juce::jmax(0.0, std::round(n.start / g) * g);
            n.length = juce::jmax(g, std::round(n.length / g) * g);
        }
    }

    if (!notes.empty())
    {
        auto& recClips = song.tracks[(size_t) juce::jmin(recTrack, (int) song.tracks.size() - 1)].clips;

        // Every recording becomes its own clip on a new take lane under the track (the first one stays on the main lane).
        double first = notes.front().start, last = 0.0;
        for (auto& n : notes) { first = juce::jmin(first, n.start); last = juce::jmax(last, n.start + n.length); }

        Clip clip;
        bool startCovered = false;   // recording began inside an existing clip: the new clip starts at its first note instead
        for (auto& c : recClips)
            if (recStartBeat >= c.start - 1.0e-9 && recStartBeat < c.start + c.length - 1.0e-9)
                startCovered = true;
        clip.start = startCovered ? first : juce::jmin(recStartBeat, first);   // otherwise it begins where recording was started
        clip.start = juce::jmax(0.0, clip.start);
        clip.length = juce::jmax(1.0, juce::jmax(last, recEndBeat) - clip.start);   // and ends where recording was stopped
        for (auto n : notes) { n.start -= clip.start; clip.notes.push_back(n); }
        if (!recClips.empty())
            clip.lane = laneCountOf(song.tracks[(size_t) juce::jmin(recTrack, (int) song.tracks.size() - 1)]);   // every recording gets its own lane
        recClips.push_back(std::move(clip));
        publishSong();
    }

    // The position line stays where recording ended.
}

void MainComponent::seek(double beat)
{
    if (!sequencer.isRecording() && !finalizePending)
        sequencer.setPositionBeats(beat);
}

void MainComponent::openPianoRoll()
{
    int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (t < 0 || t >= (int) song.tracks.size() || i < 0 || i >= (int) song.tracks[(size_t) t].clips.size())
    {
        // Only a track is selected: open the notes of its clip under (or next to) the position line.
        t = armedTrack;
        i = defaultClipFor(t);
        if (i < 0)
            return;
    }
    pianoRoll.setClip(t, i);
    fxOpen = false;                 // one panel at a time: the tabs switch between them
    fxPanel.setVisible(false);
    mixerOpen = false;
    mixer.setVisible(false);
    pianoRollOpen = true;
    pianoRoll.setVisible(true);
    resized();
}

void MainComponent::closePianoRoll()
{
    pianoRollOpen = false;
    pianoRoll.setVisible(false);
    resized();
}

void MainComponent::deleteSelectedClip()
{
    auto sel = timeline.allSelected();
    if (tracksLocked() || sel.empty())
        return;
    std::sort(sel.begin(), sel.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second > b.second; });   // highest numbers first
    bool any = false;
    for (const auto& p : sel)
        if (p.first >= 0 && p.first < (int) song.tracks.size() && p.second >= 0 && p.second < (int) song.tracks[(size_t) p.first].clips.size())
        {
            if (!any && pianoRollOpen)
                closePianoRoll();
            auto& clips = song.tracks[(size_t) p.first].clips;
            clips.erase(clips.begin() + p.second);
            any = true;
        }
    timeline.selectedClip = -1;
    timeline.extraSel.clear();
    if (any)
        publishSong();
}

// ---------------------------------------------------------------- tracks

void MainComponent::syncEngines()
{
    for (int t = 0; t < maxTracks; ++t)
    {
        auto& p = sequencer.synths[t].params;
        const Track tr = t < (int) song.tracks.size() ? song.tracks[(size_t) t] : Track();
        p.cutoff = tr.cutoff;
        p.resonance = tr.resonance;
        p.volume = tr.volume;
        p.pan = tr.pan;
        p.mute = tr.mute;
        p.envCustom = tr.env.custom;
        p.envA = tr.env.attack;
        p.envD = tr.env.decay;
        p.envS = tr.env.sustain;
        p.envR = tr.env.release;
        sequencer.setInstrument(t, tr.instrument);
    }

    if (armedTrack >= (int) song.tracks.size())
        armedTrack = (int) song.tracks.size() - 1;
    sequencer.masterVolume = song.masterVolume;
    syncInstrumentPlugins();
    timeline.armedTrack = trackActive ? armedTrack : -1;
    fxPanel.track = armedTrack;
    fxPanel.repaint();
    mixer.armedTrack = trackActive ? armedTrack : -1;
    mixer.repaint();
    sequencer.setArmedTrack(trackActive ? armedTrack : -1);
    syncEffects();
}

void MainComponent::setArmedTrack(int t)
{
    if (tracksLocked() || t < 0 || t >= (int) song.tracks.size() || t == armedTrack)
        return;
    armedTrack = t;
    trackActive = true;   // choosing another track highlights it
    syncEngines();
    showNotesForTrack(t);
}

// The clip of a track that the Notes area shows when only the track is selected:
// the one under the position line, else the next one after it, else the last one.
int MainComponent::defaultClipFor(int t) const
{
    if (t < 0 || t >= (int) song.tracks.size())
        return -1;
    const auto& clips = song.tracks[(size_t) t].clips;
    if (clips.empty())
        return -1;
    const double head = sequencer.getPositionBeats();
    int best = -1;
    for (int i = 0; i < (int) clips.size(); ++i)
    {
        const auto& c = clips[(size_t) i];
        if (head >= c.start && head < c.start + c.length)
            return i;
        if (c.start >= head && (best < 0 || c.start < clips[(size_t) best].start))
            best = i;
    }
    if (best >= 0)
        return best;
    best = 0;
    for (int i = 1; i < (int) clips.size(); ++i)
        if (clips[(size_t) i].start > clips[(size_t) best].start)
            best = i;
    return best;
}

void MainComponent::showNotesForTrack(int t)
{
    if (!pianoRollOpen || t < 0 || t >= (int) song.tracks.size())
        return;
    if (pianoRoll.getTrack() == t && pianoRoll.getClip() >= 0 && pianoRoll.getClip() < (int) song.tracks[(size_t) t].clips.size())
        return;   // already showing a clip of this track
    // Only the Notes area changes; the track stays "selected" (Del still means delete the track, not a clip).
    pianoRoll.setClip(t, defaultClipFor(t));
}

void MainComponent::setTrackInstrument(int t, Instrument instrument)
{
    if (tracksLocked() || t < 0 || t >= (int) song.tracks.size())
        return;
    auto& tr = song.tracks[(size_t) t];
    if (tr.instrument == instrument)
        return;

    // Every instrument keeps its own envelope: put the current custom one aside, bring back the new instrument's.
    if (tr.env.custom)
    {
        bool found = false;
        for (auto& [id, e] : tr.envStash)
            if (id == (int) tr.instrument) { e = tr.env; found = true; }
        if (!found)
            tr.envStash.emplace_back((int) tr.instrument, tr.env);
    }
    tr.env = Env();
    for (size_t k = 0; k < tr.envStash.size(); ++k)
        if (tr.envStash[k].first == (int) instrument)
        {
            tr.env = tr.envStash[k].second;
            tr.envStash.erase(tr.envStash.begin() + (long) k);
            break;
        }

    tr.instrument = instrument;
    // Sensible starting values for the new instrument.
    switch (instrument)
    {
        case Instrument::synth: tr.cutoff = 0.65f; tr.resonance = 0.1f; break;   // filter cutoff / resonance
        case Instrument::drums: tr.cutoff = 1.0f;  tr.resonance = 0.5f; break;   // tone open / normal decay
        case Instrument::piano: tr.cutoff = 0.5f;  tr.resonance = 0.5f; break;   // tone / decay
        case Instrument::vst:   break;
        case Instrument::bass:    tr.cutoff = 0.45f; tr.resonance = 0.4f; break;   // tone / decay
        case Instrument::organ:   tr.cutoff = 0.6f;  tr.resonance = 0.5f; break;
        case Instrument::pluck:   tr.cutoff = 0.7f;  tr.resonance = 0.6f; break;
        case Instrument::strings: tr.cutoff = 0.6f;  tr.resonance = 0.5f; break;
        case Instrument::bell:    tr.cutoff = 0.5f;  tr.resonance = 0.5f; break;
        case Instrument::lead:    tr.cutoff = 0.7f;  tr.resonance = 0.3f; break;
        case Instrument::subBass: case Instrument::acidBass: case Instrument::brass: case Instrument::sawLead:
        case Instrument::chip:    case Instrument::warmPad:  case Instrument::vibes: case Instrument::marimba:
        case Instrument::kalimba: case Instrument::harp:     case Instrument::flute:
        case Instrument::drone:   case Instrument::glassPad: case Instrument::choirPad: case Instrument::shimmerPad:
        case Instrument::darkPad: case Instrument::airPad:   case Instrument::bowed:    case Instrument::crystal:
        case Instrument::acidSquare: case Instrument::acidLead: case Instrument::squelch: case Instrument::acidStab:
        case Instrument::raveStab:   case Instrument::acidPluck:
        case Instrument::aurora:     case Instrument::tapePad:  case Instrument::cathedral: case Instrument::frozen:
        case Instrument::nebula:     case Instrument::musicBox: case Instrument::wind:      case Instrument::waves:
            tr.cutoff = 0.55f; tr.resonance = 0.5f; break;
        case Instrument::whiteNoise: case Instrument::pinkNoise: case Instrument::brownNoise:
        case Instrument::steam:      case Instrument::crackle:
            tr.cutoff = 0.9f; tr.resonance = 0.5f; break;
    }
    syncEngines();
    recordEdit();
}

void MainComponent::openInstrumentPicker(int t)
{
    if (tracksLocked() || t < 0 || t >= (int) song.tracks.size())
        return;
    setArmedTrack(t);

    std::vector<InstrumentPicker::Item> items = {
        { "Synth", "Subtractive: saw oscillator, low-pass filter", "synth subtractive saw filter", (int) Instrument::synth, "Classic" },
        { "Piano", "Electric piano, FM style", "piano keys electric ep rhodes tine", (int) Instrument::piano, "Classic" },
        { "Drum machine", "16 synthesized pads, notes C1 and up", "drum drums kit beat percussion kick snare", (int) Instrument::drums, "Classic" },
        { "Organ", "Drawbar organ: sustained, no decay", "organ drawbar hammond church keys", (int) Instrument::organ, "Keys" },
        { "Bass", "Punchy saw plus sub-octave, low-pass filtered", "bass sub low 808 bassline", (int) Instrument::bass, "Bass" },
        { "Sub bass", "Pure low sine, very deep", "sub bass sine deep low 808", (int) Instrument::subBass, "Bass" },
        { "Acid bass", "Resonant saw with a filter sweep on every note", "acid bass 303 resonant squelch sweep tb", (int) Instrument::acidBass, "Acid" },
        { "Acid square", "Square wave 303 bass with a filter sweep", "acid square 303 bass resonant tb sweep", (int) Instrument::acidSquare, "Acid" },
        { "Acid lead", "Higher, squelchy saw lead", "acid lead 303 squelch resonant melody", (int) Instrument::acidLead, "Acid" },
        { "Squelch", "Extreme resonance and a fast filter zap", "squelch zap resonant acid scream", (int) Instrument::squelch, "Acid" },
        { "Acid stab", "Short, snappy filtered chord stab", "acid stab chord short house", (int) Instrument::acidStab, "Acid" },
        { "Rave stab", "Five detuned saws, short and bright", "rave stab supersaw hoover chord", (int) Instrument::raveStab, "Acid" },
        { "Acid pluck", "Resonant saw pluck with a sweep", "acid pluck 303 short sweep", (int) Instrument::acidPluck, "Acid" },
        { "Lead", "Square lead with pulse-width movement", "lead square pulse melody solo", (int) Instrument::lead, "Leads and winds" },
        { "Saw lead", "Two detuned saws with vibrato", "saw lead supersaw detuned trance solo", (int) Instrument::sawLead, "Leads and winds" },
        { "Chip lead", "25 % pulse wave, 8-bit game sound", "chip chiptune 8-bit game pulse square", (int) Instrument::chip, "Leads and winds" },
        { "Brass", "Saw section whose filter opens after the attack", "brass trumpet horn section stab", (int) Instrument::brass, "Leads and winds" },
        { "Flute", "Soft sine with breath noise and vibrato", "flute wind breath recorder woodwind", (int) Instrument::flute, "Leads and winds" },
        { "Strings", "Warm detuned pad with a slow attack", "strings pad ensemble warm ambient orchestra", (int) Instrument::strings, "Pads and strings" },
        { "Warm pad", "Slow, dark and wide pad", "pad warm ambient soft atmosphere", (int) Instrument::warmPad, "Pads and strings" },
        { "Drone", "Deep, slowly breathing low drone", "drone ambient dark low sustain atmosphere", (int) Instrument::drone, "Ambient" },
        { "Glass pad", "Pure, glassy pad with slow shimmer", "glass pad ambient pure crystal atmosphere", (int) Instrument::glassPad, "Ambient" },
        { "Choir pad", "Soft, airy vocal-like pad", "choir pad voice vocal ambient aah", (int) Instrument::choirPad, "Ambient" },
        { "Shimmer", "Octave and fifth partials that swell and fade", "shimmer ambient octave swell evolving", (int) Instrument::shimmerPad, "Ambient" },
        { "Dark pad", "Heavy, muffled, very slow pad", "dark pad ambient heavy cinematic low", (int) Instrument::darkPad, "Ambient" },
        { "Air pad", "Breathy pad with filtered noise", "air breath wind noise texture ambient", (int) Instrument::airPad, "Ambient" },
        { "Bowed pad", "Slow bowed string swell", "bowed strings cello swell ambient", (int) Instrument::bowed, "Ambient" },
        { "Crystal", "Slow FM bell pad that evolves", "crystal bell fm evolving ambient glass", (int) Instrument::crystal, "Ambient" },
        { "Aurora", "Glowing partials that drift in and out", "aurora ambient shimmer glow evolving northern lights", (int) Instrument::aurora, "Ambient" },
        { "Tape pad", "Warm pad with wobbling tape pitch", "tape pad lofi wobble warm vintage ambient", (int) Instrument::tapePad, "Ambient" },
        { "Cathedral", "Huge, slow church organ", "cathedral organ church choir pipe ambient", (int) Instrument::cathedral, "Ambient" },
        { "Frozen", "Icy detuned saws with a slowly moving filter", "frozen ice cold pad saw ambient evolving", (int) Instrument::frozen, "Ambient" },
        { "Nebula", "Evolving FM cloud with a touch of noise", "nebula space cloud fm evolving ambient texture", (int) Instrument::nebula, "Ambient" },
        { "Music box", "Tiny, delicate music box", "music box lullaby toy bell ambient", (int) Instrument::musicBox, "Ambient" },
        { "White noise", "Steady white noise, tone sets the brightness", "white noise hiss static sound effect", (int) Instrument::whiteNoise, "Noise" },
        { "Pink noise", "Softer noise with less treble", "pink noise rain soft hiss", (int) Instrument::pinkNoise, "Noise" },
        { "Brown noise", "Deep rumbling noise", "brown noise red rumble low thunder", (int) Instrument::brownNoise, "Noise" },
        { "Wind", "Noise that whistles around the played pitch", "wind whistle noise ambient air howl", (int) Instrument::wind, "Noise" },
        { "Waves", "Swelling, rolling ocean noise", "waves ocean sea surf noise ambient", (int) Instrument::waves, "Noise" },
        { "Steam", "Short hissing burst", "steam hiss burst noise snare riser", (int) Instrument::steam, "Noise" },
        { "Crackle", "Sparse pops like vinyl or fire", "crackle vinyl fire pops dust noise", (int) Instrument::crackle, "Noise" },
        { "Pluck", "Plucked string (Karplus-Strong)", "pluck guitar string acoustic karplus", (int) Instrument::pluck, "Plucked and mallets" },
        { "Harp", "Bright, long ringing string", "harp string pluck ring", (int) Instrument::harp, "Plucked and mallets" },
        { "Bell", "FM bell, rings and fades", "bell chime glockenspiel fm", (int) Instrument::bell, "Plucked and mallets" },
        { "Vibraphone", "Soft mallet tone with tremolo", "vibraphone vibes mallet tremolo jazz", (int) Instrument::vibes, "Plucked and mallets" },
        { "Marimba", "Short, woody mallet", "marimba xylophone mallet wood", (int) Instrument::marimba, "Plucked and mallets" },
        { "Kalimba", "Plinky thumb piano", "kalimba thumb piano mbira pluck", (int) Instrument::kalimba, "Plucked and mallets" },
    };
    const auto vsts = pluginHost.instruments();
    for (size_t k = 0; k < vsts.size(); ++k)
        items.push_back({ vsts[k].name, vsts[k].manufacturerName + "  -  VST3",
                          vsts[k].name + " " + vsts[k].manufacturerName + " " + vsts[k].category + " vst plugin", 100 + (int) k, "VST3 plugins" });
    {
        // No subtitles in the overview; an "ENV" chip marks instruments for which this track has a custom envelope.
        const auto& tr = song.tracks[(size_t) t];
        for (auto& it : items)
        {
            it.detail = {};
            if (it.id < 100)
            {
                bool custom = tr.instrument == (Instrument) it.id && tr.env.custom;
                for (auto& [id, e] : tr.envStash)
                    if (id == it.id) custom = true;
                it.chipEnv = custom;
            }
        }
    }
    // Drop down directly beneath the track's instrument name.
    const auto a = timeline.getPosition() + timeline.instrumentAnchor(t);
    picker.setTopLeftPosition(juce::jlimit(0, juce::jmax(0, getWidth() - picker.getWidth()), a.x),
                              juce::jlimit(0, juce::jmax(0, getHeight() - picker.getHeight()), a.y));
    pickerTrack = t;
    picker.onHighlight = [this](int id)
    {
        // Playing a key while hovering an instrument sounds that instrument (audio only; the song is unchanged).
        if (pickerTrack < 0 || pickerTrack >= (int) song.tracks.size())
            return;
        sequencer.setInstrument(pickerTrack, id >= 0 && id < 100 ? (Instrument) id : song.tracks[(size_t) pickerTrack].instrument);
    };
    picker.open(std::move(items), (int) song.tracks[(size_t) t].instrument,
                [this, t, vsts](int id)
                {
                    if (id >= 100 && id - 100 < (int) vsts.size())
                        setTrackVst(t, vsts[(size_t) (id - 100)]);
                    else
                        setTrackInstrument(t, (Instrument) id);
                }, "Type to search instruments...");
    pickerJustOpened = true;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->pickerJustOpened = false; });
}

// ---------------------------------------------------------------- effects

// The effects of a track are edited in a popup under its header's FX button.
void MainComponent::showEffectsPopup(int t)
{
    if (t < 0 || t >= (int) song.tracks.size())
        return;
    if (t != armedTrack)
        setArmedTrack(t);
    fxPanel.track = t;
    fxOpen = true;
    layoutEffectsPopup();
    fxPanel.setVisible(true);
    fxPanel.toFront(false);
    fxJustOpened = true;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->fxJustOpened = false; });
}

void MainComponent::closeEffectsPopup()
{
    if (!fxOpen)
        return;
    fxOpen = false;
    fxPanel.setVisible(false);
}

void MainComponent::layoutEffectsPopup()
{
    if (!fxOpen)
        return;
    if (fxPanel.track < 0 || fxPanel.track >= (int) song.tracks.size())
    {
        closeEffectsPopup();
        return;
    }
    const int cards = juce::jmin((int) song.tracks[(size_t) fxPanel.track].effects.size() + 1, maxEffects);
    const int w = juce::jmin(getWidth() - 16, 20 + cards * 226 + (cards - 1) * 8);
    const int h = 200;
    const auto a = timeline.getPosition() + timeline.effectAnchor(fxPanel.track);
    fxPanel.setBounds(juce::jlimit(8, juce::jmax(8, getWidth() - w - 8), a.x + 44 - w),
                      juce::jlimit(0, juce::jmax(0, getHeight() - h), a.y), w, h);
}

void MainComponent::toggleMixer()
{
    mixerOpen = !mixerOpen;
    if (mixerOpen)
    {
        pianoRollOpen = false;
        pianoRoll.setVisible(false);
        fxOpen = false;
        fxPanel.setVisible(false);
    }
    mixer.setVisible(mixerOpen);
    resized();
}

void MainComponent::openEffectPicker(int t, bool belowHeader)
{
    if (t < 0 || t >= (int) song.tracks.size() || (int) song.tracks[(size_t) t].effects.size() >= maxEffects)
        return;

    std::vector<InstrumentPicker::Item> items;
    for (auto type : { EffectType::delay, EffectType::reverb, EffectType::chorus, EffectType::distortion, EffectType::compressor })
    {
        const auto& info = effectInfo(type);
        items.push_back({ info.name, info.detail, info.keywords, (int) type });
    }
    const auto vsts = pluginHost.effects();
    for (size_t k = 0; k < vsts.size(); ++k)
        items.push_back({ vsts[k].name, vsts[k].manufacturerName + "  -  VST3",
                          vsts[k].name + " " + vsts[k].manufacturerName + " " + vsts[k].category + " vst plugin", 100 + (int) k });

    // The effects strip sits at the bottom, so the list opens upwards from its top edge.
    if (belowHeader)
    {
        // opened from the track header's FX button: drops down directly beneath it
        const auto a = timeline.getPosition() + timeline.effectAnchor(t);
        picker.setTopLeftPosition(juce::jlimit(0, juce::jmax(0, getWidth() - picker.getWidth()), a.x),
                                  juce::jlimit(0, juce::jmax(0, getHeight() - picker.getHeight()), a.y));
    }
    else
        picker.setTopLeftPosition(juce::jlimit(0, juce::jmax(0, getWidth() - picker.getWidth()), fxPanel.getX() + 12),
                                  juce::jlimit(0, juce::jmax(0, getHeight() - picker.getHeight()), fxPanel.getBottom() + 2));
    picker.onHighlight = nullptr;
    picker.open(std::move(items), -1, [this, t, vsts](int id)
                {
                    if (id >= 100 && id - 100 < (int) vsts.size())
                        addVstEffect(t, vsts[(size_t) (id - 100)]);
                    else
                        addEffect(t, (EffectType) id);
                }, "Type to search effects...");
    pickerJustOpened = true;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->pickerJustOpened = false; });
}

void MainComponent::addEffect(int t, EffectType type)
{
    if (t < 0 || t >= (int) song.tracks.size() || type == EffectType::none)
        return;
    auto& fx = song.tracks[(size_t) t].effects;
    if ((int) fx.size() >= maxEffects)
        return;

    EffectSlot slot;
    slot.type = type;
    for (int k = 0; k < 3; ++k)
        slot.p[k] = effectInfo(type).defaults[k];
    fx.push_back(slot);
    recordEdit();
    syncEffects();
    fxPanel.repaint();
}

void MainComponent::syncEffects()
{
    for (int t = 0; t < maxTracks; ++t)
        for (int i = 0; i < maxEffects; ++i)
        {
            EffectSlot* slot = (t < (int) song.tracks.size() && i < (int) song.tracks[(size_t) t].effects.size())
                                   ? &song.tracks[(size_t) t].effects[(size_t) i] : nullptr;

            if (slot != nullptr && slot->type == EffectType::vst)
            {
                if (slot->key == 0)
                    slot->key = nextFxKey++;

                if (loadedFxKey[t][i] != slot->key && failedFxKey[t][i] != slot->key)
                {
                    closePluginWindows();
                    juce::PluginDescription desc;
                    juce::String error;
                    std::unique_ptr<juce::AudioPluginInstance> plugin;
                    if (pluginHost.find(slot->vstId, desc))
                        plugin = pluginHost.create(desc, sequencer.getSampleRate(), error);
                    if (plugin != nullptr)
                    {
                        juce::MemoryBlock state;
                        if (state.fromBase64Encoding(slot->vstState) && state.getSize() > 0)
                            plugin->setStateInformation(state.getData(), (int) state.getSize());
                        sequencer.setPluginEffect(t, i, std::move(plugin), slot->bypass);
                        loadedFxKey[t][i] = slot->key;
                    }
                    else
                    {
                        sequencer.setPluginEffect(t, i, nullptr, false);
                        loadedFxKey[t][i] = 0;
                        failedFxKey[t][i] = slot->key;
                        if (!pluginHost.isScanning())
                            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Plugin not loaded", "Could not load \"" + juce::String(slot->vstName) + "\".");
                    }
                }
                const float p[3] = { 0, 0, 0 };
                sequencer.setEffect(t, i, EffectType::vst, slot->bypass, p);
                continue;
            }

            if (loadedFxKey[t][i] != 0)
            {
                closePluginWindows();
                loadedFxKey[t][i] = 0;
            }
            failedFxKey[t][i] = 0;

            if (slot != nullptr)
                sequencer.setEffect(t, i, slot->type, slot->bypass, slot->p);
            else
            {
                const float none[3] = { 0.0f, 0.0f, 0.0f };
                sequencer.setEffect(t, i, EffectType::none, false, none);
            }
        }
}

void MainComponent::syncInstrumentPlugins()
{
    for (int t = 0; t < maxTracks; ++t)
    {
        const bool wanted = t < (int) song.tracks.size() && song.tracks[(size_t) t].instrument == Instrument::vst;
        const std::string id = wanted ? song.tracks[(size_t) t].vstId : std::string();

        if (id.empty())
        {
            if (!loadedInstrId[t].empty())
            {
                closePluginWindows();
                sequencer.setInstrumentPlugin(t, nullptr);
                loadedInstrId[t].clear();
            }
            failedInstr[t] = false;
            continue;
        }
        if (id == loadedInstrId[t])
            continue;   // loaded already (or failed once; retried after the next plugin scan)

        closePluginWindows();
        juce::PluginDescription desc;
        juce::String error;
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        if (pluginHost.find(id, desc))
            plugin = pluginHost.create(desc, sequencer.getSampleRate(), error);
        if (plugin != nullptr)
        {
            juce::MemoryBlock state;
            if (state.fromBase64Encoding(song.tracks[(size_t) t].vstState) && state.getSize() > 0)
                plugin->setStateInformation(state.getData(), (int) state.getSize());
            sequencer.setInstrumentPlugin(t, std::move(plugin));
            failedInstr[t] = false;
        }
        else
        {
            sequencer.setInstrumentPlugin(t, nullptr);
            failedInstr[t] = true;
            if (!pluginHost.isScanning())
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Plugin not loaded",
                                                       "Could not load \"" + juce::String(song.tracks[(size_t) t].vstName) + "\"." + (error.isNotEmpty() ? "\n" + error : juce::String()));
        }
        loadedInstrId[t] = id;
    }
}

void MainComponent::setTrackVst(int t, const juce::PluginDescription& d)
{
    if (tracksLocked() || t < 0 || t >= (int) song.tracks.size())
        return;
    auto& tr = song.tracks[(size_t) t];
    tr.instrument = Instrument::vst;
    tr.vstId = PluginHost::identifierOf(d).toStdString();
    tr.vstName = d.name.toStdString();
    tr.vstState.clear();
    loadedInstrId[t].clear();   // always start a fresh instance
    syncEngines();
    recordEdit();
    openInstrumentPluginWindow(t);
}

void MainComponent::addVstEffect(int t, const juce::PluginDescription& d)
{
    if (t < 0 || t >= (int) song.tracks.size() || (int) song.tracks[(size_t) t].effects.size() >= maxEffects)
        return;
    EffectSlot slot;
    slot.type = EffectType::vst;
    slot.vstId = PluginHost::identifierOf(d).toStdString();
    slot.vstName = d.name.toStdString();
    song.tracks[(size_t) t].effects.push_back(slot);
    syncEffects();
    recordEdit();
    fxPanel.repaint();
    const int idx = (int) song.tracks[(size_t) t].effects.size() - 1;
    openPluginWindow(sequencer.getEffectPlugin(t, idx), "f" + juce::String(t) + "." + juce::String(idx), slot.vstName + " - " + song.tracks[(size_t) t].name);
}

void MainComponent::captureVstStates()
{
    auto encode = [](juce::AudioPluginInstance& p)
    {
        juce::MemoryBlock block;
        p.getStateInformation(block);
        return block.toBase64Encoding().toStdString();
    };
    for (int t = 0; t < (int) song.tracks.size() && t < maxTracks; ++t)
    {
        auto& tr = song.tracks[(size_t) t];
        if (tr.instrument == Instrument::vst)
            if (auto* p = sequencer.getInstrumentPlugin(t))
                tr.vstState = encode(*p);
        for (int i = 0; i < (int) tr.effects.size() && i < maxEffects; ++i)
            if (tr.effects[(size_t) i].type == EffectType::vst)
                if (auto* p = sequencer.getEffectPlugin(t, i))
                    tr.effects[(size_t) i].vstState = encode(*p);
    }
}

void MainComponent::openPluginWindow(juce::AudioPluginInstance* plugin, const juce::String& key, const juce::String& title)
{
    if (plugin == nullptr)
        return;
    if (auto it = pluginWindows.find(key); it != pluginWindows.end())
    {
        it->second->toFront(true);
        return;
    }
    pluginWindows[key] = std::make_unique<PluginWindow>(*plugin, title, [this, key]
    {
        // Closing the window: delete it after the current event, and count the edits as a change to save.
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this), key]
        {
            if (safe != nullptr)
            {
                safe->pluginWindows.erase(key);
                safe->dirty = true;
            }
        });
    });
}

void MainComponent::closePluginWindows()
{
    if (!pluginWindows.empty())
        dirty = true;
    pluginWindows.clear();
}

void MainComponent::openInstrumentPluginWindow(int t)
{
    if (t < 0 || t >= (int) song.tracks.size() || song.tracks[(size_t) t].instrument != Instrument::vst)
        return;
    openPluginWindow(sequencer.getInstrumentPlugin(t), "i" + juce::String(t),
                     juce::String(song.tracks[(size_t) t].vstName) + " - " + song.tracks[(size_t) t].name);
}

// ---------------------------------------------------------------- clips

void MainComponent::moveClip(int from, int clip, int to, double newStart)
{
    if (tracksLocked() || from < 0 || to < 0 || from >= (int) song.tracks.size() || to >= (int) song.tracks.size())
        return;
    auto& source = song.tracks[(size_t) from].clips;
    if (clip < 0 || clip >= (int) source.size())
        return;

    timeline.extraSel.clear();   // clip numbers shift
    Clip moved = std::move(source[(size_t) clip]);
    source.erase(source.begin() + clip);
    // Never on top of another clip: nearest free spot (indices were shifted by the erase above).
    auto& target = song.tracks[(size_t) to].clips;
    if (from != to) moved.lane = 0;   // lanes are per track; tidyTakes finds the right one
    moved.start = freeClipStart(target, juce::jmax(0.0, newStart), moved.length, -1, false, moved.lane);
    target.push_back(std::move(moved));

    timeline.selectedClipTrack = to;
    timeline.selectedClip = (int) target.size() - 1;
    if (pianoRollOpen)
        pianoRoll.setClip(to, timeline.selectedClip);
    publishSong();
    setArmedTrack(to);
}

void MainComponent::trimClip(int t, int i, double newStart, double newEnd)
{
    if (tracksLocked() || t < 0 || t >= (int) song.tracks.size())
        return;
    auto& clips = song.tracks[(size_t) t].clips;
    if (i < 0 || i >= (int) clips.size() || newEnd - newStart < 1.0)
        return;

    clampClipExtent(clips, i, newStart, newEnd);   // do not run into the neighbouring clips
    if (newEnd - newStart < 1.0)
        return;
    auto& clip = clips[(size_t) i];
    const double delta = newStart - clip.start;
    const double newLength = newEnd - newStart;

    if (clip.patternLength > 0.0)
    {
        // Looped clip: only its extent changes; the pattern repeats to fill it.
        clip.start = newStart;
        clip.length = newLength;
        if (pianoRollOpen && pianoRoll.getTrack() == t && pianoRoll.getClip() == i)
            pianoRoll.setClip(t, i);
        publishSong();
        return;
    }

    // Notes keep their place on the timeline; those cut off by the new edges are removed, the last one is shortened.
    // Nothing is deleted: notes outside the new extent stay in the clip (silent and hidden) and come back
    // when the clip is made longer again.
    for (auto& n : clip.notes)
        n.start -= delta;
    clip.start = newStart;
    clip.length = newLength;

    if (pianoRollOpen && pianoRoll.getTrack() == t && pianoRoll.getClip() == i)
        pianoRoll.setClip(t, i);
    publishSong();
}

void MainComponent::toggleLoopSelectedClip()
{
    const int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (tracksLocked() || t < 0 || t >= (int) song.tracks.size())
        return;
    auto& clips = song.tracks[(size_t) t].clips;
    if (i < 0 || i >= (int) clips.size())
        return;

    auto& clip = clips[(size_t) i];
    if (clip.patternLength > 0.0)
        bakeLoop(clip);                       // loop off: the repeats become real notes
    else
        clip.patternLength = clip.length;     // loop on: drag the clip's right edge to repeat it
    if (pianoRollOpen && pianoRoll.getTrack() == t && pianoRoll.getClip() == i)
        pianoRoll.setClip(t, i);
    publishSong();
}

void MainComponent::copySelectedClip()
{
    const int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (t < 0 || t >= (int) song.tracks.size() || i < 0 || i >= (int) song.tracks[(size_t) t].clips.size())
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
    if (tracksLocked() || !haveClipboardClip || armedTrack < 0 || armedTrack >= (int) song.tracks.size())
        return;
    Clip copy = clipboardClip;
    copy.start = std::round(sequencer.getPositionBeats() * 4.0) / 4.0;   // at the position line, on the active track
    if (copy.start < 0.0)
        copy.start = 0.0;
    auto& clips = song.tracks[(size_t) armedTrack].clips;
    copy.lane = 0;
    copy.start = freeClipStart(clips, copy.start, copy.length, -1, true, copy.lane);   // lands directly after an existing clip, never on top of it
    clips.push_back(std::move(copy));
    timeline.selectedClipTrack = armedTrack;
    timeline.selectedClip = (int) clips.size() - 1;
    publishSong();
}

void MainComponent::duplicateSelectedClip()
{
    const int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (tracksLocked() || t < 0 || t >= (int) song.tracks.size())
        return;
    auto& clips = song.tracks[(size_t) t].clips;
    if (i < 0 || i >= (int) clips.size())
        return;

    Clip copy = clips[(size_t) i];
    copy.start = freeClipStart(clips, copy.start + copy.length, copy.length, -1, true, copy.lane);   // right after the original, or the next free spot
    clips.push_back(std::move(copy));
    timeline.selectedClip = (int) clips.size() - 1;
    if (pianoRollOpen)
        pianoRoll.setClip(t, timeline.selectedClip);
    publishSong();
}

// Splits the selected clip at the playhead (rounded to a quarter beat). Notes that cross the cut
// are cut in two.
void MainComponent::splitSelectedClip()
{
    int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (tracksLocked() || t < 0 || t >= (int) song.tracks.size())
        return;
    auto& clips = song.tracks[(size_t) t].clips;
    if (i < 0 || i >= (int) clips.size())
    {
        // Nothing highlighted: split the clip of the active track that is under the position line.
        t = armedTrack;
        if (t < 0 || t >= (int) song.tracks.size())
            return;
        i = -1;
        const double head = sequencer.getPositionBeats();
        for (int k = 0; k < (int) song.tracks[(size_t) t].clips.size(); ++k)
        {
            const auto& c = song.tracks[(size_t) t].clips[(size_t) k];
            if (head > c.start && head < c.start + c.length && (i < 0 || c.lane < song.tracks[(size_t) t].clips[(size_t) i].lane))
                i = k;
        }
        if (i < 0)
            return;
        timeline.selectedClipTrack = t;
    }
    auto& tclips = song.tracks[(size_t) t].clips;

    bakeLoop(tclips[(size_t) i]);   // a looped clip is split into plain clips
    const Clip original = tclips[(size_t) i];
    const double cut = std::round((sequencer.getPositionBeats() - original.start) * 4.0) / 4.0;
    if (cut <= 0.0 || cut >= original.length)
        return;   // playhead is not inside the clip

    Clip left, right;
    left.lane = right.lane = original.lane;   // both halves stay on the lane of the clip
    left.start = original.start;
    left.length = cut;
    right.start = original.start + cut;
    right.length = original.length - cut;

    for (auto n : original.notes)
    {
        const double end = n.start + n.length;
        if (end <= cut)
        {
            left.notes.push_back(n);
        }
        else if (n.start >= cut)
        {
            n.start -= cut;
            right.notes.push_back(n);
        }
        else   // crosses the cut
        {
            Note a = n, b = n;
            a.length = cut - n.start;
            b.start = 0.0;
            b.length = end - cut;
            left.notes.push_back(a);
            right.notes.push_back(b);
        }
    }

    tclips[(size_t) i] = std::move(left);
    tclips.push_back(std::move(right));
    timeline.selectedClip = i;
    timeline.selectedClipTrack = t;
    if (pianoRollOpen)
        pianoRoll.setClip(t, i);
    publishSong();
}

void MainComponent::cycleArmedTrack()
{
    setArmedTrack((armedTrack + 1) % (int) song.tracks.size());
}

void MainComponent::addTrack()
{
    if (tracksLocked() || (int) song.tracks.size() >= maxTracks)
        return;
    Track tr;
    tr.name = "Track " + std::to_string(song.tracks.size() + 1);
    song.tracks.push_back(std::move(tr));
    armedTrack = (int) song.tracks.size() - 1;
    publishSong();
    syncEngines();
}

void MainComponent::confirmDeleteTrack(int t)
{
    if (tracksLocked() || t < 0 || t >= (int) song.tracks.size())
        return;
    if (song.tracks.size() <= 1)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Delete track",
                                               "A project needs at least one track, so the last track cannot be deleted. Add another track first (T).");
        return;
    }
    const auto& tr = song.tracks[(size_t) t];
    juce::AlertWindow::showOkCancelBox(
        juce::MessageBoxIconType::QuestionIcon, "Delete track",
        "Do you want to delete \"" + juce::String(tr.name) + "\"" + (tr.clips.empty() ? juce::String() : " and its " + juce::String((int) tr.clips.size()) + " clip(s)")
            + "?\nYou can undo this with Ctrl+Z.",
        "Delete", "Cancel", this,
        juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<MainComponent>(this), t](int result)
        {
            if (result == 1 && safe != nullptr)
                safe->deleteTrack(t);
        }));
}

void MainComponent::deleteTrack(int t)
{
    if (tracksLocked() || song.tracks.size() <= 1 || t < 0 || t >= (int) song.tracks.size())
        return;
    if (pianoRollOpen)
        closePianoRoll();

    captureVstStates();
    closePluginWindows();
    song.tracks.erase(song.tracks.begin() + t);
    for (int k = t; k < maxTracks; ++k)
        loadedInstrId[k].clear();   // tracks after the deleted one move up: reload their plugins from the captured state
    timeline.selectedClip = -1;
    timeline.selectedClipTrack = 0;
    if (armedTrack > t || armedTrack >= (int) song.tracks.size())
        --armedTrack;
    publishSong();
    syncEngines();
}

bool MainComponent::keyPressed(const juce::KeyPress& k)
{
    if (pianoRollOpen && pianoRoll.handleKey(k))
        return true;

    if (k.getModifiers().isCommandDown())
    {
        const auto code = k.getKeyCode();
        const bool shift = k.getModifiers().isShiftDown();
        if (code == 'S')                         saveProject(shift);
        else if (code == 'O')                    openProject();
        else if (code == 'C')                    copySelectedClip();
        else if (k.getKeyCode() == ',')           openAudioSettings();
        else if (code == 'X')                    cutSelectedClip();
        else if (code == 'V')                    pasteClip();
        else if (code == 'N')                    newProject();
        else if (code == 'Z' && !shift)          undo();
        else if (k.getKeyCode() == juce::KeyPress::homeKey) { seek(0.0); timeline.scrollToPlayhead(); }   // Ctrl+Home: very start of the song
        else if (code == 'Y' || (code == 'Z' && shift)) redo();
        else return false;
        return true;
    }

    const auto c = k.getTextCharacter();
    if (k == juce::KeyPress::escapeKey && (pianoRollOpen || mixerOpen || fxOpen)) { if (fxOpen) closeEffectsPopup(); else if (pianoRollOpen) closePianoRoll(); else toggleMixer(); }
    else if (k == juce::KeyPress::returnKey)                                   openPianoRoll();
    else if (k == juce::KeyPress::spaceKey)                                    togglePlay();
    else if (c == 'r' || c == 'R')                                             toggleRecord();
    else if (c == 'm' || c == 'M')                                             sequencer.setMetronome(!sequencer.isMetronomeOn());
    else if (k == juce::KeyPress::tabKey)                                      cycleArmedTrack();
    else if (c == 't' || c == 'T')                                             addTrack();
    else if (c == 'i' || c == 'I')                                             openInstrumentPicker(armedTrack);
    else if (c == 'l' || c == 'L')                                             toggleLoopSelectedClip();
    else if (c == 'p' || c == 'P')                                             openInstrumentPluginWindow(armedTrack);
    else if (k == juce::KeyPress::F2Key)                                       timeline.startRename(armedTrack);
    else if (c == 'j' || c == 'J')                                             timeline.scrollToPlayhead();
    else if (c == 'e' || c == 'E')                                             showEffectsPopup(armedTrack);
    else if (c == 'h' || c == 'H')                                             toggleChordMode();
    else if (c == 'x' || c == 'X')                                             toggleMixer();
    else if (c == '+')                                                         timeline.zoomBy(1.25);
    else if (c == '-')                                                         timeline.zoomBy(0.8);
    else if (c == '0')                                                         timeline.zoomBy(0.0);
    else if (c == 'd' || c == 'D')                                             duplicateSelectedClip();
    else if (c == 's' || c == 'S')                                             splitSelectedClip();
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
        if (timeline.selectedClip >= 0) deleteSelectedClip();   // a clip is selected: delete it
        else                            confirmDeleteTrack(armedTrack);   // otherwise the selected (armed) track, after asking
    }
    else return false;
    return true;
}

// ---------------------------------------------------------------- UI

void MainComponent::setKeyLock(int index)
{
    keyLockIndex = index;
    static const char* nm[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    static const int major[7] = { 0, 2, 4, 5, 7, 9, 11 }, mi[7] = { 0, 2, 3, 5, 7, 8, 10 };
    int mask = 0;
    if (index >= 0)
        for (int k = 0; k < 7; ++k)
            mask |= 1 << (((index % 12) + (index >= 12 ? mi[k] : major[k])) % 12);
    keyLockMask = mask;
    keyButton.setButtonText(index < 0 ? juce::String("Key: off") : juce::String("Key: ") + nm[index % 12] + (index >= 12 ? " minor" : " major"));
    keyButton.setToggleState(index >= 0, juce::dontSendNotification);
    for (auto& h : keyHeld) h = -1;
    updateChordScale();
}

void MainComponent::showKeyLockMenu()
{
    static const char* nm[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    juce::PopupMenu m;
    m.addItem(1, "Off", true, keyLockIndex < 0);
    for (int mode = 0; mode < 2; ++mode)
    {
        m.addSeparator();
        for (int k = 0; k < 12; ++k)
            m.addItem(100 + mode * 12 + k, juce::String(nm[k]) + (mode == 0 ? " major" : " minor"), true, keyLockIndex == mode * 12 + k);
    }
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&keyButton), [safe = juce::Component::SafePointer<MainComponent>(this)](int r)
    {
        if (safe == nullptr || r == 0) return;
        safe->setKeyLock(r == 1 ? -1 : r - 100);
    });
}

void MainComponent::toggleChordMode()
{
    chordMode = !chordMode.load();
    chordButton.setToggleState(chordMode.load(), juce::dontSendNotification);
    updateChordScale();
}

// The key of the armed track (or the chosen fallback key when it has no notes) as a pitch-class mask.
void MainComponent::updateChordScale()
{
    int tonic = chordKeyTonic;
    bool minor = chordKeyMinor;
    if (keyLockIndex >= 0)
    {
        tonic = keyLockIndex % 12;
        minor = keyLockIndex >= 12;   // a locked key wins over the detected one
    }
    else if (armedTrack >= 0 && armedTrack < (int) song.tracks.size())
        detectTrackKey(song.tracks[(size_t) armedTrack], tonic, minor);   // keeps the fallback when empty
    static const int major[7] = { 0, 2, 4, 5, 7, 9, 11 }, mi[7] = { 0, 2, 3, 5, 7, 8, 10 };
    int mask = 0;
    for (int k = 0; k < 7; ++k)
        mask |= 1 << ((tonic + (minor ? mi[k] : major[k])) % 12);
    chordScaleMask = mask;
}

void MainComponent::timerCallback()
{
    if (++tick % 30 == 0)
    {
        rescanInputs();
        saveSettingsIfChanged();
    }
    if (tick % 900 == 0 && dirty)   // autosave backup every 30 s while there are unsaved changes
        writeProject(autosaveFile());

    if (auto* top = getTopLevelComponent())
        if (const auto t = projectTitle(); t != shownTitle)
        {
            shownTitle = t;
            top->setName(t);
        }

    if (chordMode.load() && tick % 6 == 0)
        updateChordScale();

    sequencer.setSoloTrack(trackActive ? armedTrack : -1);   // a highlighted track plays alone

    // Highlighted clips play alone; with nothing highlighted everything plays.
    {
        auto sel = timeline.allSelected();
        sel.erase(std::remove_if(sel.begin(), sel.end(), [&](const std::pair<int, int>& p)
        {
            return p.first < 0 || p.first >= (int) song.tracks.size() || p.second < 0 || p.second >= (int) song.tracks[(size_t) p.first].clips.size();
        }), sel.end());
        if (sel != lastSolo)
        {
            lastSolo = sel;
            sequencer.setSolo(sel);
        }
    }

    // Playback stops by itself: at the end of the selected clip, else at the end of the last clip of an unmuted track.
    // Only if it started before that point, and never while recording.
    {
        const bool playing = sequencer.isPlaying() && !sequencer.isRecording();
        if (!playing)
            stopAtBeat = -1.0;
        else
        {
            const double pos = sequencer.getPositionBeats();
            double end = -1.0;
            if (!lastSolo.empty())
            {
                for (const auto& p : lastSolo)
                {
                    const auto& c = song.tracks[(size_t) p.first].clips[(size_t) p.second];
                    end = juce::jmax(end, c.start + c.length);
                }
            }
            else
            {
                for (int ti = 0; ti < (int) song.tracks.size(); ++ti)
                    if (!song.tracks[(size_t) ti].mute && (!trackActive || ti == armedTrack))
                        for (const auto& c : song.tracks[(size_t) ti].clips)
                            end = juce::jmax(end, c.start + c.length);
            }

            if (!wasPlayingForStop)
                stopAtBeat = (end >= 0.0 && pos < end) ? 1.0 : -1.0;   // here: "armed" flag, 1 = may stop
            if (stopAtBeat >= 0.0 && end >= 0.0 && pos >= end)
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
        const int et = pianoRollOpen ? pianoRoll.getTrack() : -1, ec = pianoRollOpen ? pianoRoll.getClip() : -1;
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
            const int b0 = (int) std::floor(c.start / 4.0) + 1, b1 = juce::jmax(b0, (int) std::ceil((c.start + c.length) / 4.0));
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
        playButton.setToggleState(playing && !recording, juce::dontSendNotification);
    recButton.setToggleState(recording, juce::dontSendNotification);
    clickButton.setToggleState(sequencer.isMetronomeOn(), juce::dontSendNotification);
    quantizeButton.setToggleState(quantizeRec, juce::dontSendNotification);
    bpmSlider.setEnabled(!playing && !finalizePending);

    const double beat = sequencer.getPositionBeats();
    if (beat < 0.0)
        positionLabel.setText(juce::String(juce::jlimit(1, 3, (int) std::ceil(-(beat - recStartBeat) - 1.0e-9))), juce::dontSendNotification);
    else
        positionLabel.setText(juce::String::formatted("%03d:%d", (int) (beat / 4.0) + 1, (int) std::fmod(beat, 4.0) + 1),
                              juce::dontSendNotification);

    // Show the take as it is being played (notes still held grow up to the playhead).
    timeline.countdown = (recording && beat < recStartBeat) ? juce::jlimit(1, 3, (int) std::ceil(recStartBeat - beat - 1.0e-9)) : 0;
    // After stopping, the take stays visible until it has been turned into a clip (no flicker in between).
    timeline.showLive = recording || finalizePending;
    if (recording || finalizePending)
    {
        timeline.liveStart = recStartBeat;
        timeline.liveNotes = collectRecordedNotes(recording ? beat : recEndBeat);
    }
    else
    {
        timeline.liveNotes.clear();
    }

    timeline.trackHeldNotes();
    timeline.followPlayhead();
    timeline.repaint();
    dial.repaint();
    if (pianoRollOpen)
        pianoRoll.repaint();
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    menuBar.setBounds(r.removeFromTop(menuH));
    r.removeFromBottom(statusH);
    auto bar = r.removeFromTop(topBarH).reduced(10, 10);

    dial.setBounds(bar.withWidth(bar.getHeight()));   // song overview on the left

    // Transport in the middle, tempo and position on the right.
    const int transportW = 44 + 8 + 44 + 16 + 92;
    auto transport = bar.withSizeKeepingCentre(transportW, bar.getHeight());
    playButton.setBounds(transport.removeFromLeft(44));  transport.removeFromLeft(8);
    recButton.setBounds(transport.removeFromLeft(44));   transport.removeFromLeft(16);
    clickButton.setBounds(transport.removeFromLeft(92));
    quantizeButton.setBounds(bar.removeFromRight(96));   // far right
    bar.removeFromRight(8);
    chordButton.setBounds(bar.removeFromRight(76));
    bar.removeFromRight(8);
    keyButton.setBounds(bar.removeFromRight(112));
    bar.removeFromRight(16);

    positionLabel.setBounds(bar.removeFromRight(86));
    bar.removeFromRight(8);
    bpmSlider.setBounds(bar.removeFromRight(86));

    // Bottom panel: one panel at a time (Notes or Effects) under a tab strip that also acts as the resize handle.
    const bool bottomOpen = pianoRollOpen || mixerOpen;
    tabs.setVisible(true);          // the tab strip is always there; panels open beneath it
    {
        // The track view keeps its size: an open panel slides over its lower part instead of squeezing it.
        auto whole = r;
        const int minH = mixerOpen ? 270 : 150;   // the mixer strips need some height
        bottomH = juce::jlimit(minH, juce::jmax(minH, r.getHeight() * 7 / 10), bottomH);
        auto stripArea = r.removeFromBottom(BottomTabs::height);
        auto panel = bottomOpen ? whole.removeFromBottom(bottomH) : stripArea;
        tabs.active = mixerOpen ? 1 : pianoRollOpen ? 0 : -1;
        tabs.notesEnabled = timeline.selectedClip >= 0 || pianoRollOpen || defaultClipFor(armedTrack) >= 0;
        tabs.setBounds(panel.removeFromTop(BottomTabs::height));
        tabs.repaint();
        pianoRoll.setBounds(panel);
        mixer.setBounds(panel);
        timeline.setBounds(r);   // r is now everything above the tab strip
    }
    layoutEffectsPopup();
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(bg);
    g.setColour(dim);
    g.setFont(12.0f);
    auto area = juce::Rectangle<int>(12, getHeight() - statusH, getWidth() - 24, statusH);
    g.drawText("MIDI: " + deviceNames.trim().replace("\n", ", "), area.removeFromLeft(220), juce::Justification::centredLeft);
    g.drawText("Space play   R rec   T track   I instrument   E effects   J find line   Enter edit   D copy   S split   Del   Ctrl+Z undo   Ctrl+S save",
               area, juce::Justification::centredRight);
}


// ---------------------------------------------------------------- menu bar

juce::StringArray MainComponent::AppMenu::getMenuBarNames()
{
    return { "File", "Edit", "Track", "Transport", "View" };
}

juce::PopupMenu MainComponent::AppMenu::getMenuForIndex(int index, const juce::String&)
{
    juce::PopupMenu m;
    auto& o = owner;
    const bool hasClip = o.timeline.selectedClip >= 0;
    switch (index)
    {
        case 0:
            m.addItem(1, "New project\tCtrl+N");
            m.addItem(2, "Open...\tCtrl+O");
            m.addSeparator();
            m.addItem(3, "Save\tCtrl+S");
            m.addItem(4, "Save as...\tCtrl+Shift+S");
            m.addSeparator();
            m.addItem(8, "Audio settings...\tCtrl+,");
            m.addItem(9, "MIDI input devices...");
            m.addItem(51, "Scan for VST3 plugins (new ones)");
            m.addItem(52, "Full rescan of VST3 plugins");
            m.addItem(50, "MIDI learn...");
            m.addItem(34, "Count-in before recording", true, o.countIn);
            m.addSeparator();
            m.addItem(6, "Export MIDI file...");
            m.addItem(7, "Export WAV (audio)...");
            m.addSeparator();
            m.addItem(5, "Quit");
            break;
        case 1:
            m.addItem(10, "Undo\tCtrl+Z", !o.undoStack.empty());
            m.addItem(11, "Redo\tCtrl+Y", !o.redoStack.empty());
            m.addSeparator();
            m.addItem(16, "Cut clip\tCtrl+X", hasClip);
            m.addItem(17, "Copy clip\tCtrl+C", hasClip);
            m.addItem(18, "Paste clip at position line\tCtrl+V", o.haveClipboardClip);
            m.addSeparator();
            m.addItem(12, "Edit notes (piano roll)\tEnter", hasClip);
            m.addItem(13, "Duplicate clip\tD", hasClip);
            m.addItem(19, "Loop clip (drag its right edge to repeat)\tL", hasClip, hasClip && o.song.tracks[(size_t) o.timeline.selectedClipTrack].clips[(size_t) o.timeline.selectedClip].patternLength > 0.0);
            m.addItem(14, "Split clip at playhead\tS", hasClip);
            m.addItem(15, "Delete clip\tDel", hasClip);
            break;
        case 2:
            m.addItem(20, "Add track\tT");
            m.addItem(21, "Change instrument...\tI");
            m.addItem(22, "Add effect...");
            m.addItem(24, "Rename track\tF2");
            m.addItem(25, "Open plugin window\tP", o.song.tracks[(size_t) o.armedTrack].instrument == Instrument::vst);
            m.addItem(23, "Next track\tTab");
            m.addSeparator();
            m.addItem(70, "Chord mode (one key plays a chord)\tH", true, o.chordMode.load());
            {
                static const char* nm[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
                juce::PopupMenu keys;
                for (int mode = 0; mode < 2; ++mode)
                {
                    if (mode == 1) keys.addSeparator();
                    for (int k = 0; k < 12; ++k)
                        keys.addItem(100 + mode * 12 + k, juce::String(nm[k]) + (mode == 0 ? " major" : " minor"), true,
                                     o.chordKeyTonic == k && o.chordKeyMinor == (mode == 1));
                }
                m.addSubMenu("Chord key for empty tracks", keys);
            }
            break;
        case 3:
            m.addItem(30, "Play / stop\tSpace");
            m.addItem(31, "Record\tR");
            m.addItem(32, "Start of track\tHome");
            m.addItem(35, "End of track\tEnd");
            m.addItem(36, "Show position line\tJ");
            m.addSeparator();
            m.addItem(33, "Metronome click\tM", true, o.sequencer.isMetronomeOn());
            {
                juce::PopupMenu speed;
                static const char* speedNames[] = { "Half speed (every 2 beats)", "Normal (every beat)", "Double (1/8 notes)", "Four times (1/16 notes)" };
                static const double speedSteps[] = { 2.0, 1.0, 0.5, 0.25 };
                for (int k = 0; k < 4; ++k)
                    speed.addItem(80 + k, speedNames[k], true, o.sequencer.getClickStep() == speedSteps[k]);
                m.addSubMenu("Metronome speed", speed);
            }
            m.addItem(37, "Quantize while recording", true, o.quantizeRec);
            {
                juce::PopupMenu grid;
                static const char* gridNames[] = { "1/4 note", "1/8 note", "1/16 note", "1/32 note" };
                for (int k = 0; k < 4; ++k)
                    grid.addItem(60 + k, gridNames[k], true, o.quantizeIndex == k);
                m.addSubMenu("Quantize grid", grid);
            }
            break;
        case 4:
            m.addItem(42, "Mixer\tX", true, o.mixerOpen);
            m.addSeparator();
            m.addItem(43, "Zoom in\t+", true, false);
            m.addItem(44, "Zoom out\t-", true, false);
            m.addItem(45, "Reset zoom\t0", true, false);
            m.addItem(41, "Piano roll\tEnter", hasClip, o.pianoRollOpen);
            break;
    }
    return m;
}

void MainComponent::AppMenu::menuItemSelected(int id, int)
{
    auto& o = owner;
    if (id >= 100 && id < 124)
    {
        o.chordKeyTonic = (id - 100) % 12;
        o.chordKeyMinor = id >= 112;
        o.updateChordScale();
        o.grabKeyboardFocus();
        return;
    }
    switch (id)
    {
        case 1:  o.newProject(); break;
        case 2:  o.openProject(); break;
        case 3:  o.saveProject(false); break;
        case 4:  o.saveProject(true); break;
        case 5:  o.requestQuit(); break;
        case 6:  o.exportMidi(); break;
        case 8:  o.openAudioSettings(); return;
        case 9:  o.openMidiSettings(); return;
        case 51: o.scanPlugins(false); return;
        case 52: o.scanPlugins(true); return;
        case 50: o.openMidiLearn(); return;
        case 7:  o.exportWav(); break;
        case 10: o.undo(); break;
        case 11: o.redo(); break;
        case 12: case 41: o.openPianoRoll(); break;
        case 13: o.duplicateSelectedClip(); break;
        case 19: o.toggleLoopSelectedClip(); break;
        case 16: o.cutSelectedClip(); break;
        case 17: o.copySelectedClip(); break;
        case 18: o.pasteClip(); break;
        case 14: o.splitSelectedClip(); break;
        case 15: o.deleteSelectedClip(); break;
        case 20: o.addTrack(); break;
        case 21: o.openInstrumentPicker(o.armedTrack); return;   // picker takes focus itself
        case 22: o.openEffectPicker(o.armedTrack); return;
        case 24: o.timeline.startRename(o.armedTrack); return;
        case 25: o.openInstrumentPluginWindow(o.armedTrack); return;
        case 23: o.setArmedTrack((o.armedTrack + 1) % (int) o.song.tracks.size()); break;
        case 30: o.togglePlay(); break;
        case 31: o.toggleRecord(); break;
        case 32: case 35:
        {
            double first = 0.0, last = 0.0; bool any = false;
            for (const auto& cl : o.song.tracks[(size_t) o.armedTrack].clips)
            { first = any ? juce::jmin(first, cl.start) : cl.start; last = juce::jmax(last, cl.start + cl.length); any = true; }
            o.seek(id == 32 ? first : last);
            o.timeline.scrollToPlayhead();
            break;
        }
        case 36: o.timeline.scrollToPlayhead(); break;
        case 33: o.sequencer.setMetronome(!o.sequencer.isMetronomeOn()); break;
        case 34: o.countIn = !o.countIn; break;
        case 37: o.quantizeRec = !o.quantizeRec; o.updateQuantizeButton(); break;
        case 80: case 81: case 82: case 83:
        {
            static const double speedSteps[] = { 2.0, 1.0, 0.5, 0.25 };
            o.sequencer.setClickStep(speedSteps[id - 80]);
            break;
        }
        case 60: case 61: case 62: case 63: o.quantizeIndex = id - 60; o.quantizeRec = true; o.updateQuantizeButton(); break;
        case 70: o.toggleChordMode(); break;
        case 42: o.toggleMixer(); break;
        case 43: o.timeline.zoomBy(1.25); break;
        case 44: o.timeline.zoomBy(0.8); break;
        case 45: o.timeline.zoomBy(0.0); break;
    }
    o.grabKeyboardFocus();
}
