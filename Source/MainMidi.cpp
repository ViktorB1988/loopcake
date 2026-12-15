// MIDI input, MIDI learn, chord mode and key lock, MIDI and audio settings dialogs
#include "MainComponent.h"
#include "Palette.h"
#include "MainCommon.h"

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
            info.setColour(juce::Label::textColourId, Palette::text);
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

// Things a beginner should be told about. Each notice goes away by itself once its cause is fixed.
void MainComponent::updateNotices()
{
    if (deviceNames == "none")
        notices.post("midi", "No MIDI input detected. Plug in your keyboard or controller (File > MIDI input devices lists what was found).", NoticeBar::Kind::warning);
    else if (deviceNames.isNotEmpty())
        notices.clear("midi");

    auto* dev = deviceManager.getCurrentAudioDevice();
    if (dev == nullptr || !dev->isPlaying())
        notices.post("audio", "No audio output is running, so nothing can be heard. Check the sound card or open the audio settings (Ctrl+,).", NoticeBar::Kind::warning);
    else
        notices.clear("audio");
}

void MainComponent::rescanInputs()
{
    auto available = juce::MidiInput::getAvailableDevices();
    bool changed = false;

    juce::StringArray added, gone;   // for the short message in the status row
    for (auto it = inputs.begin(); it != inputs.end();)
    {
        const auto id = (*it)->getIdentifier();
        const bool plugged = std::any_of(available.begin(), available.end(),
                                         [&](const juce::MidiDeviceInfo& d) { return d.identifier == id; });
        const bool still = plugged && !disabledMidi.contains(id);
        if (still) { ++it; }
        else
        {
            if (!plugged)
                gone.add((*it)->getName());   // (switching a device off in the settings is not a disconnect)
            (*it)->stop(); it = inputs.erase(it); changed = true;
        }
    }

    for (auto& info : available)
    {
        const bool open = std::any_of(inputs.begin(), inputs.end(),
                                      [&](const auto& in) { return in->getIdentifier() == info.identifier; });
        if (open || disabledMidi.contains(info.identifier)) continue;
        if (auto in = juce::MidiInput::openDevice(info.identifier, this))
        {
            in->start();
            added.add(in->getName());
            inputs.push_back(std::move(in));
            changed = true;
        }
    }

    if (!added.isEmpty() || !gone.isEmpty())
    {
        statusMessage = !added.isEmpty() ? "MIDI controller found: " + added.joinIntoString(", ")
                                         : "MIDI controller disconnected: " + gone.joinIntoString(", ");
        statusMessageUntilMs = juce::Time::getMillisecondCounter() + 5000;
        repaint();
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
            sounding = Music::nearestInMask(mask, key);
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

    const bool stepRec = stepRecording.load() && msg.isNoteOnOrOff();
    auto stepEvent = [this, stepRec](int pitch, float velocity, bool on)
    {
        if (stepRec)
            juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this), pitch, velocity, on]
            {
                if (safe != nullptr)
                    safe->stepRecordEvent(pitch, velocity, on);
            });
    };

    if (msg.isNoteOn() && chordMode.load())
    {
        const int root = msg.getNoteNumber(), mask = chordScaleMask.load();
        auto next = [&](int from, int lo, int hi) { return Music::nextScaleNote(mask, from, lo, hi); };   // first scale note lo..hi semitones above 'from'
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
        {
            stepEvent(p, msg.getFloatVelocity(), true);
            sequencer.addLiveMidi(juce::MidiMessage::noteOn(msg.getChannel(), p, msg.getVelocity()));
        }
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
            {
                stepEvent(p, 0.0f, false);
                sequencer.addLiveMidi(juce::MidiMessage::noteOff(msg.getChannel(), p));
            }
            return;
        }
    }
    if (msg.isNoteOn())
        stepEvent(msg.getNoteNumber(), msg.getFloatVelocity(), true);
    else if (msg.isNoteOff())
        stepEvent(msg.getNoteNumber(), 0.0f, false);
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
    options.dialogBackgroundColour = Palette::card;
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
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
    options.dialogBackgroundColour = Palette::card;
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
    options.dialogBackgroundColour = Palette::card;
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

void MainComponent::setKeyLock(int index)
{
    keyLockIndex = index;
    keyLockMask = Music::keyMask(index);
    keyButton.setButtonText(index < 0 ? juce::String("Key: off") : juce::String("Key: ") + Music::keyName(index));
    keyButton.setToggleState(index >= 0, juce::dontSendNotification);
    for (auto& h : keyHeld) h = -1;
    updateChordScale();
}

void MainComponent::showKeyLockMenu()
{
    juce::PopupMenu m;
    m.addItem(1, "Off", true, keyLockIndex < 0);
    for (int mode = 0; mode < 2; ++mode)
    {
        m.addSeparator();
        for (int k = 0; k < 12; ++k)
            m.addItem(100 + mode * 12 + k, juce::String(Music::keyName(k, mode == 1)), true, keyLockIndex == mode * 12 + k);
    }
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&keyButton), [safe = juce::Component::SafePointer<MainComponent>(this)](int r)
    {
        if (safe == nullptr || r == 0) return;
        safe->setKeyLock(r == 1 ? -1 : r - 100);
        safe->song.keyLock = safe->keyLockIndex;   // (kept with the project)
        safe->publishSong("key");
    });
}

void MainComponent::showTimeSigMenu()
{
    static const int sigs[][2] = { { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 6, 4 }, { 6, 8 }, { 7, 8 }, { 9, 8 }, { 12, 8 } };
    juce::PopupMenu m;
    for (int i = 0; i < 9; ++i)
        m.addItem(1 + i, juce::String(sigs[i][0]) + "/" + juce::String(sigs[i][1]), true, sigs[i][0] == song.timeSigNum && sigs[i][1] == song.timeSigDen);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&timeSigButton), [safe = juce::Component::SafePointer<MainComponent>(this)](int r)
    {
        if (safe == nullptr || r == 0) return;
        const double beat = safe->sequencer.getPositionBeats();
        safe->song.timeSigNum = sigs[r - 1][0];
        safe->song.timeSigDen = sigs[r - 1][1];
        safe->publishSong("timesig");
        safe->sequencer.setPositionBeats(beat);
        safe->timeline.repaint();
        safe->stepSeq.repaint();
        safe->pianoRoll.repaint();
        safe->dial.repaint();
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
    chordScaleMask = Music::scaleMask(tonic, minor);
}
