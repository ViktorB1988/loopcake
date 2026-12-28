// Tracks: arming, instruments, picker, add / delete, syncing track settings to the engines, piano roll open / close
#include "MainComponent.h"
#include "PluginToggles.h"
#include "MainCommon.h"
#include "../engine/SongEdit.h"

void MainComponent::choosePlugins()
{
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(new PluginToggles(pluginHost, [safe = juce::Component::SafePointer<MainComponent>(this)]
    {
        if (safe != nullptr)
        {
            safe->refreshInstrumentDock();
            safe->resized();
        }
    }));
    options.dialogTitle = "VST3 plugins";
    options.dialogBackgroundColour = Palette::card;
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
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

void MainComponent::openPianoRoll()
{
    int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (t < 0 || t >= (int) song.tracks.size() || i < 0 || i >= (int) song.tracks[(size_t) t].clips.size())
    {
        // Only a track is selected: open the notes of its clip under (or next to) the position line.
        t = armedTrack;
        i = defaultClipFor(t);   // (-1: no notes yet, the empty grid is shown)
        if (t < 0 || t >= (int) song.tracks.size())
            return;
    }
    if (!autoSwitch && t < maxTracks)
        panelPref[t] = 1;
    if (const auto sel = timeline.allSelected(); sel.size() > 1 && t == timeline.selectedClipTrack && i == timeline.selectedClip)
        pianoRoll.setGroup(sel, t, i);   // several highlighted clips are edited together
    else
        pianoRoll.setClip(t, i);
    fxOpen = false;                 // one panel at a time: the tabs switch between them
    fxPanel.setVisible(false);
    mixerOpen = false;              // the mixer and the notes / steps panel are never open together
    mixer.setVisible(false);
    if (! soundPinned)
    {
        soundOpen = false;
        soundPanel.setVisible(false);
        unfollowSound();
    }
    stopStepRecording();
    stepsOpen = false;
    stepSeq.setVisible(false);
    pianoRollOpen = true;
    pianoRoll.setVisible(true);
    resized();
}

void MainComponent::openPreferredPanel()
{
    const int sel = timeline.selectedClipTrack;
    const int t = SongEdit::validTrack(song, sel) && timeline.selectedClip >= 0 ? sel : armedTrack;
    if (prefersSteps(t))
    {
        autoSwitch = true;
        openSteps();
        autoSwitch = false;
    }
    else
        openPianoRoll();
}

void MainComponent::openSteps()
{
    if (!autoSwitch && armedTrack >= 0 && armedTrack < maxTracks)
        panelPref[armedTrack] = 2;
    fxOpen = false;
    fxPanel.setVisible(false);
    mixerOpen = false;
    mixer.setVisible(false);
    if (! soundPinned)
    {
        soundOpen = false;
        soundPanel.setVisible(false);
        unfollowSound();
    }
    pianoRollOpen = false;
    pianoRoll.setVisible(false);
    stepsOpen = true;
    lastStepSig = -1;
    syncStepSequencer();
    stepSeq.setVisible(true);
    resized();
}

void MainComponent::closeSteps()
{
    stopStepRecording();
    stepsOpen = false;
    stepSeq.setVisible(false);
    resized();
}

// The step sequencer follows the armed track and the highlighted clip (else the clip under the position line).
void MainComponent::syncStepSequencer()
{
    const int t = armedTrack;
    const bool sel = timeline.selectedClipTrack == t && SongEdit::validClip(song, t, timeline.selectedClip);
    const auto all = timeline.allSelected();
    const bool multi = sel && all.size() > 1;
    int sig = t * 1000 + (sel ? timeline.selectedClip + 1 : 0);
    if (multi)
        for (const auto& r : all)
            sig += 1000003 * (r.first * 97 + r.second + 1);   // the group changes with its members
    const bool valid = SongEdit::validClip(song, stepSeq.getTrack(), stepSeq.getClip());
    if (sig != lastStepSig || (!valid && stepSeq.getClip() >= 0))
    {
        lastStepSig = sig;
        if (multi)
            stepSeq.setGroup(all, t, timeline.selectedClip);
        else
            stepSeq.setClip(t, sel ? timeline.selectedClip : defaultClipFor(t));
    }
}

void MainComponent::closePianoRoll()
{
    pianoRollOpen = false;
    pianoRoll.setVisible(false);
    resized();
}

void MainComponent::syncEngines()
{
    refreshAutoColours();
    sequencer.applyTrackSettings(song);

    if (armedTrack >= (int) song.tracks.size())
        armedTrack = (int) song.tracks.size() - 1;
    syncInstrumentPlugins();
    timeline.armedTrack = trackActive ? armedTrack : -1;
    if (fxPanel.lane < 0)
        fxPanel.track = armedTrack;   // (a lane's effects stay on their track)
    fxPanel.repaint();
    mixer.armedTrack = trackActive ? armedTrack : -1;
    mixer.repaint();
    sequencer.setArmedTrack(trackActive ? armedTrack : -1);
    syncEffects();
    picker.reapplyAudition();   // an edit must not end the trying out of an instrument (after syncEffects: a favourite's too)
    dock.reapplyAudition();
}

void MainComponent::tryFavourite(const Track& sound, int t)
{
    if (!SongEdit::validTrack(song, t))
        return;
    if (sound.instrument != Instrument::vst)
        endPluginTrial();
    else if (!tryPlugin(sound, t))
        return;
    SongEdit::SoundCopy copy;
    copy.track = sound;
    Song trial = *playbackSong();
    const float volume = trial.tracks[(size_t) t].volume, pan = trial.tracks[(size_t) t].pan;
    SongEdit::pasteSound(trial, copy, t, -1);
    auto& tr = trial.tracks[(size_t) t];
    tr.volume = volume;
    tr.pan = pan;
    // Plugin effects are not part of a trial: a loaded one stays in its slot, the favourite's own are left out.
    const auto& real = song.tracks[(size_t) t].effects;
    for (size_t i = 0; i < tr.effects.size(); ++i)
        if (i < real.size() && real[i].type == EffectType::vst)
            tr.effects[i] = real[i];
        else if (tr.effects[i].type == EffectType::vst)
            tr.effects[i].type = EffectType::none;
    sequencer.setSong(std::make_shared<Song>(trial), true);   // (the arpeggiator is read from the song)
    sequencer.applySettings(trial);
    favouriteTrial = true;
}

bool MainComponent::tryPlugin(const Track& sound, int t)
{
    if (trialPluginTrack == t && trialPluginId == sound.vstId && trialPluginState == sound.vstState)
        return true;   // it is in place already
    endPluginTrial();
    if (tracksLocked() || SongEdit::isNovationPlay(sound.vstId))
        return false;
    const LoadingSpinner::Scope spinning(loadingSpinner, *this);
    auto plugin = takeCachedPlugin(sound.vstId, sound.vstState);
    if (plugin == nullptr)
    {
        juce::PluginDescription desc;
        juce::String error;
        if (pluginHost.find(sound.vstId, desc))
            plugin = pluginHost.create(desc, sequencer.getSampleRate(), error);
        juce::MemoryBlock state;
        if (plugin != nullptr && state.fromBase64Encoding(sound.vstState) && state.getSize() > 0)
            plugin->setStateInformation(state.getData(), (int) state.getSize());
    }
    if (plugin == nullptr)
    {
        sayStatus("\"" + juce::String(sound.vstName) + "\" could not be loaded");
        return false;
    }
    captureVstStates();     // the track's own settings, while its plugin is still in place
    closePluginWindows();   // (a window must not show the one or the other by accident)
    trialHeld = sequencer.takeInstrumentPlugin(t);
    sequencer.setInstrumentPlugin(t, std::move(plugin));
    trialPluginTrack = t;
    trialPluginId = sound.vstId;
    trialPluginState = sound.vstState;
    return true;
}

void MainComponent::endPluginTrial()
{
    if (trialPluginTrack < 0)
        return;
    const int t = trialPluginTrack;
    trialPluginTrack = -1;
    closePluginWindows();
    cachePlugin(trialPluginId, trialPluginState, sequencer.takeInstrumentPlugin(t));   // (quick to try again)
    if (trialHeld != nullptr)
        sequencer.setInstrumentPlugin(t, std::move(trialHeld));
}

void MainComponent::endFavouriteTrial()
{
    endPluginTrial();
    if (!favouriteTrial)
        return;
    favouriteTrial = false;
    sequencer.setSong(playbackSong(), true);
    sequencer.applySettings(song);
}

// An instrument being tried out belongs to the track it was clicked for: before the highlighted track, the track numbers or the
// song change, it ends. The list under the track header goes with it (it would pick for the old track).
void MainComponent::endInstrumentTrial()
{
    dock.cancelAudition();
    if (picker.isVisible() && picker.auditions)
        picker.close();
}

void MainComponent::setArmedTrack(int t)
{
    soundTrack = -1;   // picking a track brings the Sound view back to it
    if (tracksLocked() || t < 0 || t >= (int) song.tracks.size() || t == armedTrack)
        return;
    unfollowSound();   // (nor does a lane view of an earlier visit come back)
    endInstrumentTrial();
    armedTrack = t;
    trackActive = true;   // choosing another track highlights it
    syncEngines();
    timeline.ensureTrackVisible(t);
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
    // Another track was chosen while Notes or Steps is open: show the view this track prefers (when it has a clip for the piano roll).
    if ((pianoRollOpen || stepsOpen) && t >= 0 && t < (int) song.tracks.size())
    {
        if (stepsOpen && !prefersSteps(t) && defaultClipFor(t) >= 0)
        {
            autoSwitch = true;
            openPianoRoll();
            autoSwitch = false;
            return;
        }
        if (pianoRollOpen && prefersSteps(t))
        {
            autoSwitch = true;
            openSteps();
            autoSwitch = false;
            return;
        }
    }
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

    if (tr.instrument == Instrument::vst)
        captureVstStates();   // keep the plugin's preset, in case it is picked again

    tr.instrument = instrument;
    startingTone(instrument, tr.cutoff, tr.resonance);
    syncEngines();
    recordEdit();
}

void MainComponent::openInstrumentPicker(int t)
{
    if (tracksLocked() || t < 0 || t >= (int) song.tracks.size())
        return;
    setArmedTrack(t);
    if (instrumentDock)   // it is open already, or was closed: then it comes back
    {
        if (instrumentDockClosed)
        {
            instrumentDockClosed = false;
            dockShown = {};
            resized();
        }
        refreshInstrumentDock();
        dock.focusSearch();
        return;
    }

    // Drop down directly beneath the track's instrument name.
    const auto a = timeline.getPosition() + timeline.instrumentAnchor(t);
    picker.setSize(340, picker.getHeight());   // (the effect list is narrower)
    picker.setTopLeftPosition(juce::jlimit(0, juce::jmax(0, getWidth() - picker.getWidth()), a.x),
                              juce::jlimit(0, juce::jmax(0, getHeight() - picker.getHeight()), a.y));
    picker.onPin = [this] { setInstrumentDock(true); };
    picker.onPinBottom = [this] { setInstrumentDock(true, true); };
    showInstrumentList(picker, t);
    pickerJustOpened = true;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->pickerJustOpened = false; });
}

void MainComponent::setInstrumentDock(bool on, bool bottom, bool floating)
{
    // (called from the button of a list that goes away: change it once that click is over)
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this), on, bottom, floating]
    {
        if (safe == nullptr || (safe->instrumentDock == on && (! on || (safe->instrumentDockBottom == bottom && safe->listFloat == floating))))
            return;
        auto& o = *safe;
        o.instrumentDock = on;
        o.instrumentDockBottom = bottom;
        o.listFloat = floating;
        o.instrumentDockClosed = false;
        o.picker.close();
        o.dockShown = {};
        o.dock.close();   // (also on the way to the other side: it is filled anew)
        o.resized();
        o.refreshInstrumentDock();
        o.grabKeyboardFocus();
    });
}

void MainComponent::closeInstrumentDock()
{
    // (called from a button of the list: it goes away once that click is over)
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)]
    {
        if (safe == nullptr)
            return;
        safe->instrumentDockClosed = true;
        safe->dockShown = {};
        safe->dock.close();
        safe->resized();
        safe->grabKeyboardFocus();
    });
}

// Follows the highlighted track and what it plays.
void MainComponent::refreshInstrumentDock()
{
    if (! instrumentDock || instrumentDockClosed || armedTrack < 0 || armedTrack >= (int) song.tracks.size())
        return;
    const auto& tr = song.tracks[(size_t) armedTrack];
    const auto now = juce::String(activeProject) + "/" + juce::String(armedTrack) + "/" + juce::String((int) tr.instrument) + "/" + juce::String(tr.vstId)
                     + "/" + juce::String((int) pluginHost.isScanning()) + "/" + juce::String((int) tr.env.custom) + "/" + juce::String(Palette::currentTheme) + "/" + juce::String(favouritesRevision) + "/" + juce::String(pluginHost.disabledRevision);
    if (now == dockShown && dock.isVisible())
        return;
    dockShown = now;
    dock.floating = listFloat;
    dock.atBottom = instrumentDockBottom && ! listFloat;
    showInstrumentList(dock, armedTrack);
}

std::vector<InstrumentPicker::Item> MainComponent::builtInInstruments()
{
    std::vector<InstrumentPicker::Item> items = {
        { "Synth", "Subtractive: saw oscillator, low-pass filter", "synth subtractive saw filter", (int) Instrument::synth, "Classic" },
        { "Piano", "Electric piano, FM style", "piano keys electric ep rhodes tine", (int) Instrument::piano, "Classic" },
        { "Drum machine", "16 synthesized pads, notes C1 and up", "drum drums kit beat percussion kick snare", (int) Instrument::drums, "Classic" },
        { "Organ", "Drawbar organ: sustained, no decay", "organ drawbar hammond church keys", (int) Instrument::organ, "Classic" },
        { "Bass", "Punchy saw plus sub-octave, low-pass filtered", "bass sub low 808 bassline", (int) Instrument::bass, "Bass" },
        { "Sub bass", "Pure low sine, very deep", "sub bass sine deep low 808", (int) Instrument::subBass, "Bass" },
        { "Reese bass", "Three detuned saws that growl and drift", "reese bass dnb drum and bass detuned growl techno dark", (int) Instrument::reeseBass, "Bass" },
        { "FM bass", "Hard, metallic FM bass that mellows out", "fm bass growl metallic dx digital techno", (int) Instrument::fmBass, "Bass" },
        { "Moog bass", "Fat, round saw + square bass with a soft sweep", "moog bass analog fat round classic synth", (int) Instrument::moogBass, "Bass" },
        { "Wobble bass", "Filter wobbling about 2.5 times a second", "wobble bass dubstep lfo wub", (int) Instrument::wobbleBass, "Bass" },
        { "Rumble bass", "Saturated deep sine: the dark rumble under a kick", "rumble bass techno kick sub saturated dark low", (int) Instrument::rumbleBass, "Bass" },
        { "Pluck bass", "Round plucked string bass", "pluck bass string finger acoustic electric", (int) Instrument::pluckBass, "Bass" },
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
        { "Clarinet", "Hollow, woody reed (odd harmonics)", "clarinet wood woodwind reed hollow orchestra", (int) Instrument::clarinet, "Wood and brass" },
        { "Oboe", "Nasal, penetrating double reed", "oboe wood woodwind reed nasal orchestra", (int) Instrument::oboe, "Wood and brass" },
        { "Bassoon", "Low, reedy and warm", "bassoon wood woodwind reed low orchestra", (int) Instrument::bassoon, "Wood and brass" },
        { "Saxophone", "Reedy sax with delayed vibrato and a little growl", "sax saxophone alto tenor jazz wood brass reed", (int) Instrument::saxophone, "Wood and brass" },
        { "Trumpet", "Bright brass that blats open on every note", "trumpet brass horn bright fanfare", (int) Instrument::trumpet, "Wood and brass" },
        { "Trombone", "Darker, slower brass", "trombone brass slide horn dark", (int) Instrument::trombone, "Wood and brass" },
        { "French horn", "Mellow, round brass with a soft attack", "french horn brass mellow round orchestra", (int) Instrument::frenchHorn, "Wood and brass" },
        { "Recorder", "Pure, simple wooden flute with a little chiff", "recorder wood flute woodwind pure simple", (int) Instrument::recorder, "Wood and brass" },
        { "Pan flute", "Airy flute with plenty of breath", "pan flute panpipes breath airy wood woodwind", (int) Instrument::panFlute, "Wood and brass" },
        { "Xylophone", "Bright wooden bars with a quick 'tok'", "xylophone wood mallet bars percussion marimba wooden", (int) Instrument::xylophone, "Wooden percussion" },
        { "Wood block", "Short, hollow wooden knock", "wood block woodblock knock percussion click wooden", (int) Instrument::woodBlock, "Wooden percussion" },
        { "Temple block", "Rounder, lower wooden thump", "temple block wood thump percussion hollow wooden", (int) Instrument::templeBlock, "Wooden percussion" },
        { "Log drum", "Round slit-drum tone that drops in pitch", "log drum slit drum wood tongue amapiano percussion wooden", (int) Instrument::logDrum, "Wooden percussion" },
        { "Claves", "Two hard sticks: a very short tick", "claves sticks wood tick percussion wooden", (int) Instrument::claves, "Wooden percussion" },
        { "Strings", "Warm detuned pad with a slow attack", "strings pad ensemble warm ambient orchestra", (int) Instrument::strings, "Pads and strings" },
        { "Warm pad", "Slow, dark and wide pad", "pad warm ambient soft atmosphere", (int) Instrument::warmPad, "Pads and strings" },
        { "Neon brass", "Swelling film-score synth brass", "neon brass cyberpunk blade runner synthwave cinematic cs80", (int) Instrument::neonBrass, "Cyberpunk" },
        { "Sync lead", "Tearing hard-sync lead", "sync lead cyberpunk neon scream aggressive synthwave", (int) Instrument::syncLead, "Cyberpunk" },
        { "Chrome bass", "Distorted, moving bass with a clean sub", "chrome bass cyberpunk distorted grit industrial synthwave", (int) Instrument::chromeBass, "Cyberpunk" },
        { "Hologram", "Glassy, flickering digital keys", "hologram cyberpunk digital glass fm keys bell data", (int) Instrument::hologram, "Cyberpunk" },
        { "Megacity drone", "Dark city wall of sound with faint rain", "megacity drone cyberpunk city rain dark ambient", (int) Instrument::megacity, "Cyberpunk" },
        { "Air raid siren", "Wailing siren that winds up and down", "air raid siren dystopian alarm war warning", (int) Instrument::airRaid, "Dystopian" },
        { "Broken radio", "Crushed static that cuts out", "broken radio dystopian static glitch noise lofi transmission", (int) Instrument::brokenRadio, "Dystopian" },
        { "Doom bell", "Huge cracked bell that tolls for a long time", "doom bell dystopian toll funeral dark metal", (int) Instrument::doomBell, "Dystopian" },
        { "Iron clang", "Struck metal from a dead factory", "iron clang dystopian metal factory industrial percussion anvil", (int) Instrument::ironClang, "Dystopian" },
        { "Reactor hum", "Throbbing electrical hum", "reactor hum dystopian electric power drone buzz", (int) Instrument::reactorHum, "Dystopian" },
        { "Analog brass", "Classic 80s synth brass", "analog brass synth 80s poly jump horn", (int) Instrument::analogBrass, "Synth brass" },
        { "Brass stab", "Short, punchy brass hit", "brass stab synth hit short punchy funk", (int) Instrument::brassStab, "Synth brass" },
        { "Braam", "Huge, snarling trailer horn", "braam brass synth trailer cinematic huge dark inception", (int) Instrument::braam, "Synth brass" },
        { "Soft brass", "Mellow brass that swells in", "soft brass synth mellow swell warm horn", (int) Instrument::softBrass, "Synth brass" },
        { "Laser brass", "Resonant brass that swoops onto the note", "laser brass synth neon swoop resonant synthwave", (int) Instrument::laserBrass, "Synth brass" },
        { "Theremin", "Wavering tone that slides into each note", "theremin eerie scifi horror wavering vibrato ghost", (int) Instrument::theremin, "Eerie" },
        { "Ghost choir", "Faint voices drifting out of tune", "ghost choir eerie voices horror haunted spooky", (int) Instrument::ghostChoir, "Eerie" },
        { "Haunted music box", "Sour, sagging music box", "haunted music box eerie horror creepy toy detuned", (int) Instrument::hauntedBox, "Eerie" },
        { "Whispers", "Breathy murmurs that seem to talk", "whispers eerie voices breath horror spooky murmur", (int) Instrument::whispers, "Eerie" },
        { "Glass harmonica", "Thin, singing rubbed glass", "glass harmonica eerie crystal singing rubbed ethereal", (int) Instrument::glassHarmonica, "Eerie" },
        { "Bloom", "Soft pad that swells and slowly opens up", "bloom pad ambient swell open evolving soft flower", (int) Instrument::bloom, "Ambient" },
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
        { "PA chime", "The 'ding-dong' before an announcement", "pa chime announcement mall airport station ding dong gong", (int) Instrument::paChime, "Plucked and mallets" },
        { "Marimba", "Short, woody mallet", "marimba xylophone mallet wood", (int) Instrument::marimba, "Plucked and mallets" },
        { "Kalimba", "Plinky thumb piano", "kalimba thumb piano mbira pluck", (int) Instrument::kalimba, "Plucked and mallets" },
    };
    return items;
}

void MainComponent::showInstrumentList(InstrumentPicker& list, int t)
{
    auto items = builtInInstruments();
    const auto vsts = pluginHost.instruments();
    for (size_t k = 0; k < vsts.size(); ++k)
        items.push_back({ vsts[k].name, vsts[k].manufacturerName + "  -  VST3",
                          vsts[k].name + " " + vsts[k].manufacturerName + " " + vsts[k].category + " vst plugin", 100 + (int) k, "VST3 plugins" });
    Favourites::load(favourites);   // another window of the program may have changed the file
    {
        std::vector<InstrumentPicker::Item> mine;   // listed first
        for (size_t k = 0; k < favourites.size(); ++k)
            mine.push_back({ favourites[k].name, {}, favourites[k].name + " favourite favorite", favouriteId + (int) k, "Favourites" });
        items.insert(items.begin(), mine.begin(), mine.end());
    }
    // The categories in alphabetical order, the favourites staying on top and the plugins last (within a category the order above holds).
    std::stable_sort(items.begin(), items.end(), [](const InstrumentPicker::Item& a, const InstrumentPicker::Item& b)
    {
        const auto key = [](const InstrumentPicker::Item& i)
        {
            return i.group == "Favourites" ? juce::String("0") : (i.group == "VST3 plugins" ? "2" : "1") + juce::String(i.group);
        };
        return key(a).compareIgnoreCase(key(b)) < 0;
    });
    list.onRightClick = [this, shown = favourites](int id)
    {
        if (id < favouriteId || id - favouriteId >= (int) shown.size())
            return false;
        showFavouriteMenu(shown[(size_t) (id - favouriteId)].name);
        return true;
    };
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
    list.onHighlight = [this, t, mine = favourites](int id)
    {
        // Playing a key after clicking an instrument or a favourite sounds it (audio only; the song is unchanged).
        if (id >= favouriteId && id - favouriteId < (int) mine.size() && t < (int) song.tracks.size() && t == armedTrack)
            return tryFavourite(mine[(size_t) (id - favouriteId)].sound, t);
        endFavouriteTrial();
        if (t < (int) song.tracks.size())
            sequencer.setInstrument(t, id >= 0 && id < 100 && t == armedTrack ? (Instrument) id : song.tracks[(size_t) t].instrument);
    };
    list.canTry = [mine = favourites](int id)
    {
        if (id >= favouriteId)   // (never Play: a second copy of it crashes Loopcake)
        {
            if (id - favouriteId >= (int) mine.size())
                return false;
            const auto& sound = mine[(size_t) (id - favouriteId)].sound;
            return sound.instrument != Instrument::vst || ! SongEdit::isNovationPlay(sound.vstId);
        }
        return id >= 0 && id < 100;
    };
    list.auditions = true;
    list.searchable = true;
    list.level = [this] { return armedTrack >= 0 && armedTrack < maxTracks ? meterLevels[armedTrack] : 0.0f; };
    int current = (int) song.tracks[(size_t) t].instrument;
    if (song.tracks[(size_t) t].instrument == Instrument::vst)   // a plugin track starts on its plugin
        for (size_t k = 0; k < vsts.size(); ++k)
            if (PluginHost::identifierOf(vsts[k]).toStdString() == song.tracks[(size_t) t].vstId)
                current = 100 + (int) k;
    list.open(std::move(items), current,
                [this, t, vsts, mine = favourites](int id)
                {
                    if (id >= favouriteId)
                    {
                        if (id - favouriteId < (int) mine.size())
                        {
                            const auto& favourite = mine[(size_t) (id - favouriteId)];
                            SongEdit::SoundCopy sound;
                            sound.track = favourite.sound;
                            applySound(sound, t, -1, true, favourite.name + " applied.");
                            dockShown = {};   // (the docked list marks the track's instrument again, not the favourite)
                        }
                    }
                    else if (id >= 100 && id - 100 < (int) vsts.size())
                        setTrackVst(t, vsts[(size_t) (id - 100)]);
                    else
                        setTrackInstrument(t, (Instrument) id);
                }, "Search instruments...", true);
}

void MainComponent::copySoundOf(int t, int lane)
{
    if (!SongEdit::validTrack(song, t))
        return;
    captureVstStates();   // the plugins' settings as they are now
    soundClip = SongEdit::copySound(song, t, lane);
    timeline.canPasteSound = true;
    sayStatus("Sound copied from " + juce::String(song.tracks[(size_t) t].name) + (lane >= 0 ? ", lane " + juce::String(lane + 1) : juce::String()) + ".");
}

void MainComponent::pasteSoundTo(int t, int lane)
{
    if (soundClip)
        applySound(*soundClip, t, lane, false, "Sound pasted.");
}

// keepMix: the track keeps its own volume and balance (a favourite is a sound, not a place in the mix).
void MainComponent::applySound(const SongEdit::SoundCopy& sound, int t, int lane, bool keepMix, const juce::String& done)
{
    if (tracksLocked() || !SongEdit::validTrack(song, t))
        return;
    captureVstStates();
    committed = song;   // undoing the paste brings back the presets as they are now
    const float volume = song.tracks[(size_t) t].volume, pan = song.tracks[(size_t) t].pan;
    const bool all = SongEdit::pasteSound(song, sound, t, lane);
    if (keepMix && lane < 0)
    {
        song.tracks[(size_t) t].volume = volume;
        song.tracks[(size_t) t].pan = pan;
    }
    if (lane < 0)
    {
        // The pasted plugin effects are new instances (assigned here, so that the undo history knows them).
        for (auto& e : song.tracks[(size_t) t].effects)
            if (e.type == EffectType::vst)
                e.key = nextFxKey++;
        song.pasteSerial = ++lastPasteSerial;
        song.pasteTrack = t;
        releaseTrackPlugins(t);
    }
    publishSong();
    syncEngines();
    fxPanel.repaint();
    timeline.repaint();
    sayStatus(all ? done
                  : lane >= 0 ? juce::String("Sound settings pasted. A lane plays its track's instrument.")
                              : juce::String("Settings pasted, but Novation Play can only run on one track."));
}

void MainComponent::saveAsFavourite(int t)
{
    if (tracksLocked() || !SongEdit::validTrack(song, t))
        return;
    const auto& tr = song.tracks[(size_t) t];
    const juce::String suggested = tr.instrument == Instrument::vst ? juce::String(tr.vstName) : juce::String(tr.name);
    auto* w = new juce::AlertWindow("Save as favourite", "Name of the sound:", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor("name", suggested);
    w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    FlatLook::compactAlert(*w, "Name of the sound:");
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<MainComponent>(this), w, t](int r)
    {
        const auto name = w->getTextEditorContents("name").trim().substring(0, 24);
        if (r != 1 || safe == nullptr || name.isEmpty() || !SongEdit::validTrack(safe->song, t))
            return;
        safe->captureVstStates();
        const auto sound = SongEdit::copySound(safe->song, t, -1).track;
        bool replaced = false;
        const bool stored = safe->changeFavourites([&](std::vector<Favourite>& list)
        {
            for (auto& f : list)
                if (f.name.equalsIgnoreCase(name))   // the same name again: that one is replaced
                {
                    f = { name, sound };
                    replaced = true;
                    return;
                }
            list.push_back({ name, sound });
        });
        if (stored)
            safe->sayStatus(name + (replaced ? " updated in the favourites." : " saved to the favourites."));
    }), true);
}

// The file is read again before every change: another window of the program may have written it meanwhile.
bool MainComponent::changeFavourites(const std::function<void(std::vector<Favourite>&)>& change)
{
    std::vector<Favourite> list;
    bool stored = Favourites::load(list);
    if (stored)
    {
        change(list);
        stored = Favourites::save(list);
    }
    if (stored)
        favourites = std::move(list);
    else
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Favourites",
                                               "Could not write the favourites file:\n" + Favourites::file().getFullPathName());
    ++favouritesRevision;
    refreshInstrumentDock();
    return stored;
}

// Right-click on a favourite in the instrument list. Found by name: the list may change while the menu is open.
void MainComponent::showFavouriteMenu(const juce::String& name)
{
    juce::PopupMenu menu;
    menu.addSectionHeader(name);
    menu.addItem(1, "Rename...");
    menu.addItem(2, "Overwrite with this track's sound");
    menu.addItem(3, "Delete");
    menu.showMenuAsync(juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<MainComponent>(this), name](int choice)
    {
        if (choice == 0 || safe == nullptr)
            return;
        safe->picker.close();
        auto named = [name](const Favourite& f) { return f.name == name; };
        if (choice == 1)
        {
            auto* w = new juce::AlertWindow("Rename favourite", "Name of the sound:", juce::MessageBoxIconType::NoIcon);
            w->addTextEditor("name", name);
            w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
            w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
            FlatLook::compactAlert(*w, "Name of the sound:");
            w->enterModalState(true, juce::ModalCallbackFunction::create([safe, w, name, named](int r)
            {
                const auto renamed = w->getTextEditorContents("name").trim().substring(0, 24);
                if (r != 1 || safe == nullptr || renamed.isEmpty())
                    return;
                bool taken = false;
                safe->changeFavourites([&](std::vector<Favourite>& list)
                {
                    for (const auto& f : list)
                        taken = taken || (f.name != name && f.name.equalsIgnoreCase(renamed));
                    if (auto it = std::find_if(list.begin(), list.end(), named); it != list.end() && ! taken)
                        it->name = renamed;
                });
                if (taken)
                    safe->sayStatus("There is already a favourite called " + renamed + ".");
            }), true);
            return;
        }
        if (choice == 2)
        {
            if (! SongEdit::validTrack(safe->song, safe->armedTrack))
                return;
            safe->captureVstStates();
            const auto sound = SongEdit::copySound(safe->song, safe->armedTrack, -1).track;
            safe->changeFavourites([&](std::vector<Favourite>& list)
            {
                if (auto it = std::find_if(list.begin(), list.end(), named); it != list.end())
                    it->sound = sound;
            });
        }
        else if (choice == 3)
            safe->changeFavourites([&](std::vector<Favourite>& list) { std::erase_if(list, named); });
    });
}

// Lets go of the plugins of a track, so that the next sync loads them again with the settings in the song
// (the same plugin would otherwise keep its old ones).
void MainComponent::releaseTrackPlugins(int t)
{
    if (t < 0 || t >= maxTracks)
        return;
    closePluginWindows();
    sequencer.setInstrumentPlugin(t, nullptr);
    loadedInstrId[t].clear();
    for (int i = 0; i < maxEffects; ++i)
    {
        if (sequencer.getEffectPlugin(t, i) != nullptr)
            sequencer.setPluginEffect(t, i, nullptr, false);
        loadedFxKey[t][i] = 0;
        failedFxKey[t][i] = 0;
    }
}

void MainComponent::cycleArmedTrack()
{
    setArmedTrack((armedTrack + 1) % (int) song.tracks.size());
}

void MainComponent::addTrack()
{
    if (tracksLocked())
        return;
    endInstrumentTrial();
    const int from = armedTrack;
    const int t = SongEdit::addTrack(song);
    if (t < 0)
        return;
    captureVstStates();   // so that a plugin's preset is copied as it is now
    SongEdit::copyInstrument(song, from, t);
    unfollowSound();
    armedTrack = t;
    publishSong();
    syncEngines();
    timeline.ensureTrackVisible(t);   // the new track is brought into view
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

// Puts a track at another position (dragged by its header). Everything that belongs to a track by number moves with it.
void MainComponent::moveTrack(int from, int to)
{
    if (tracksLocked() || from == to || from < 0 || to < 0 || from >= (int) song.tracks.size() || to >= (int) song.tracks.size())
        return;
    if (pianoRollOpen)
        closePianoRoll();
    if (stepsOpen)
        closeSteps();

    endInstrumentTrial();
    captureVstStates();
    closePluginWindows();
    SongEdit::moveTrack(song, from, to);
    unfollowSound();

    // The per-track settings that are not part of the song follow the track.
    auto follow = [&](auto* arr)
    {
        const auto keep = arr[from];
        if (from < to) for (int k = from; k < to; ++k) arr[k] = arr[k + 1];
        else           for (int k = from; k > to; --k) arr[k] = arr[k - 1];
        arr[to] = keep;
    };
    follow(soloed);
    follow(soloedLanes);
    follow(timeline.soloed);
    follow(mixer.soloed);
    follow(panelPref);
    timeline.trackMoved(from, to);
    for (int k = juce::jmin(from, to); k <= juce::jmax(from, to); ++k)
        loadedInstrId[k].clear();   // plugins are reloaded from the captured state for their new track number
    auto newIndex = [&](int i) { return i == from ? to : (from < to ? (i > from && i <= to ? i - 1 : i) : (i >= to && i < from ? i + 1 : i)); };
    armedTrack = newIndex(armedTrack);
    timeline.selectedClip = -1;
    timeline.extraSel.clear();
    timeline.selectedClipTrack = newIndex(juce::jlimit(0, (int) song.tracks.size() - 1, timeline.selectedClipTrack));
    publishSong();
    syncEngines();
}

void MainComponent::deleteTrack(int t)
{
    if (tracksLocked() || song.tracks.size() <= 1 || t < 0 || t >= (int) song.tracks.size())
        return;
    if (pianoRollOpen)
        closePianoRoll();

    endInstrumentTrial();
    captureVstStates();
    closePluginWindows();
    SongEdit::removeTrack(song, t);
    unfollowSound();
    for (int k = t; k < maxTracks; ++k)
        loadedInstrId[k].clear();   // tracks after the deleted one move up: reload their plugins from the captured state
    timeline.selectedClip = -1;
    timeline.selectedClipTrack = 0;
    if (armedTrack == t)
    {
        trackActive = false;   // the highlighted track is gone: no other track takes over the highlight
        armedTrack = juce::jmin(armedTrack, (int) song.tracks.size() - 1);
    }
    else if (armedTrack > t)
        --armedTrack;          // the highlighted track moved up: it stays the highlighted one
    publishSong();
    syncEngines();
}

// S button: soloed tracks are the only ones that play (a highlighted clip still plays alone).
// Solo is a listening state, not part of the project.
void MainComponent::setTrackSolo(int t, bool on)
{
    if (t < 0 || t >= (int) song.tracks.size() || t >= maxTracks)
        return;
    soloed[t] = on;
    timeline.soloed[t] = mixer.soloed[t] = on;
    timeline.repaint();
    mixer.repaint();
}
