#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "FloatWindow.h"
#include "Sequencer.h"
#include "../engine/Song.h"
#include <functional>
#include "EffectInfo.h"
#include "FlatLook.h"
#include "BottomTabs.h"
#include "ProjectTabs.h"
#include "EffectsPanel.h"
#include "InstrumentPicker.h"
#include "MelodiesPanel.h"
#include "MelodyPreview.h"
#include "MelodyRecorderPanel.h"
#include "BeatBuilderPanel.h"
#include "MidiLearn.h"
#include "MixerPanel.h"
#include "EffectInfo.h"
#include "SoundPanel.h"
#include "Favourites.h"
#include "CakeDial.h"
#include "PluginHost.h"
#include "LoadingSpinner.h"
#include <map>
#include <set>
#include <optional>
#include "../engine/SongEdit.h"
#include "PianoRollComponent.h"
#include "StepSequencer.h"
#include "ProjectFile.h"
#include "TimelineComponent.h"
#include "NoticeBar.h"
#include "VirtualKeyboardBar.h"
#include "Cloud.h"
#include "ClipSoundPanel.h"

// Main view: transport bar (play, record, click, tempo, filter) above the timeline.
//   Space = play/stop, R = record, M = metronome, Home = rewind, Delete = remove selected clip,
//   Enter / double-click clip = piano roll, Esc = close piano roll, Tab = next track, T = add track,
//   I = instrument list, E = effects panel, D = duplicate clip, S = split clip at the playhead, Ctrl+Z / Ctrl+Y = undo / redo.
class MainComponent : public juce::Component,
                      private juce::MidiInputCallback,
                      private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    std::function<void()> onThemeChanged;   // the window recolours its frame
    void setTheme(int index);               // Palette::Theme
    void requestQuit();
    // What the auto-save knows about a tab.
    struct CloudSync
    {
        unsigned edits = 0;        // counts the edits of this tab
        bool behind = false;       // edited since the cloud got it
        bool paused = false;       // waiting for a manual save
        juce::uint32 sentAt = 0;   // when it was last sent (0 = not yet)
    };
    // Several projects can be open at once (tabs above the transport bar). The live one is in the members below; the others are parked here.
    struct OpenProject
    {
        Song song, committed;
        std::vector<Song> undo, redo;
        juce::File file;
        juce::String name;   // the name of a project that has no file yet (set by renaming it)
        bool dirty = false;
        double position = 0.0;
        Cloud::Link cloud;
        CloudSync sync;
        int key = 0;         // tells the tabs apart for the clipboard (0 = not asked yet)
        juce::var view;      // how it was looked at (see captureView)
    };
    // Every project keeps its own view: track height, zoom, scroll position and selected track. It is not part of the
    // project file (looking around does not make it unsaved): it is kept in session.json and, by file or cloud project, in views.json.
    juce::var captureView() const;
    void applyView(const juce::var& view);
    juce::var rememberedView(const juce::File& file, const Cloud::Link& link);
    void rememberView();                // of the project on screen
    void rememberView(const juce::File& file, const Cloud::Link& link, const juce::var& view);
    juce::var views;                    // views.json, once read
    bool switchingProject = false;      // the view is being replaced: nothing to remember
    int activeProjectKey();
    void sayStatus(const juce::String& text);                 // a short message in the status line
    void showPasted(const std::vector<std::pair<int, int>>& placed);   // brings pasted clips into view and says where they are
    void storeActiveProject(bool leaving = false);   // live project -> its tab (leaving: it goes off screen, the undo history moves)
    void loadProjectState(int index);             // a tab -> live project
    void switchProject(int index);
    void addProject(Song s, const juce::File& f, bool isDirty, bool forceNewTab = false);   // opens a new tab (or reuses an empty untitled one)
    void closeProject(int index);
    void moveProject(int from, int to);           // rearranges the tabs
    void copyClipsToProject(int target);          // the highlighted clip(s) are copied into another open project (same track number and position)
    void refreshProjectTabs();
    bool replaceableTab() const;                  // the live project is an untouched, empty, unnamed one
    void quitStep(int from);   // asks about unsaved changes, then quits the app

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    std::function<void()> onClosing;   // nothing more to ask: the window can vanish while the rest is saved and unloaded
    bool spaceBar(bool repeat);   // Space in any Loopcake window; false: it belongs to what is being typed into
    bool keyStateChanged(bool isKeyDown) override;
    void parentHierarchyChanged() override { grabKeyboardFocus(); }
    void mouseDown(const juce::MouseEvent&) override;
    juce::MouseCursor getMouseCursor() override;

private:
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage&) override;
    void timerCallback() override;
    void rescanInputs();
    // Novation Launchkey in DAW mode (MainLaunchkey.cpp)
    struct LaunchkeyDevice;
    static bool isLaunchkeyDawPort(const juce::String& name);
    void rescanLaunchkey();
    void updateLaunchkey();
    void reconnectLaunchkey();   // closes and opens its ports again, and back into DAW mode
    size_t launchkeyPluginWindows = 0;     // as seen last: one that closes may have taken the keyboard along
    juce::uint32 launchkeyReconnectMs = 0; // when to reconnect after that (0 = not due)
    bool wasForeground = true;   // (to notice the app coming back to the front)
    juce::uint32 launchkeyRetakeMs = 0;   // when to take the keyboard a second time (0 = not due)
    void closeLaunchkey();

    void publishSong(const juce::String& coalesceKey = {}, bool keepVoices = false);
    void recordEdit(const juce::String& coalesceKey = {});   // push an undo step (merged while dragging)
    juce::String lastEditKey;
    juce::uint32 lastEditMs = 0;
    juce::String silenceReason() const;   // why Play would be silent (empty: something is heard)
    void togglePlay();
    void toggleRecord();
    // Step recording (step sequencer open): time stands still. Each key you play is entered at the highlighted column; when all keys
    // are up the highlight moves on to the next column. Space adds a rest. Record (R) again, or any other panel, ends it.
    void toggleStepRecording();
    void stopStepRecording();
    void stepRecordEvent(int pitch, float velocity, bool on);   // message thread
    void stepAdvance(int steps);
    void stepBackspace();   // deletes the previous step's notes and moves the highlight back
    std::atomic<bool> stepRecording { false };
    std::set<int> stepHeld;
    bool stepPending = false;
    void startRecording(bool silent = false);
    void handleRecordKey();
    int recCutLane = -1;       // lane of the clips cut (S) from the running recording: all of them stay on one lane (-1: not chosen yet)
    bool recCutMade = false;   // S was pressed during this recording
    bool cutRecordingClip();   // S while recording: what was played so far becomes a clip, recording goes on
    void stretchSelectedClips(double factor);
    void pollRecordHold();
    juce::uint32 rKeyDownMs = 0, recBtnDownMs = 0;
    bool recLongFired = false;
    void stopAll();
    void finalizeRecording();
    void toggleMuteSelectedClips();
    void selectAllClips();
    void openClipSoundPanel();       // side panel: tone / envelope / pan / ARP of the highlighted clips
    void closeClipSoundPanel();
    void refreshClipPanel();
    void clipSoundEdit(const juce::String& key, const std::function<void(LaneSettings& over, const Track&, const Clip&)>& f);   // ARP for the highlighted clips (their notes are arpeggiated)
    void createSectionFromSelection();
    void renameSection(int index);
    void commitLoopPasses();
    std::vector<Note> recordedPassNotes(int pass);
    std::vector<Note> collectRecordedNotes(double endBeat) const;
    void seek(double beat);
    void deleteSelectedClip();
    void openPianoRoll();
    void openSteps();
    // Each track remembers whether you last edited it as notes (piano roll) or as steps; drum-machine tracks start with steps.
    signed char panelPref[maxTracks] {};   // 0 = default, 1 = notes, 2 = steps
    bool autoSwitch = false;               // the panel is changing by itself (another track was chosen): do not count it as a choice
    bool prefersSteps(int t) const
    {
        if (t < 0 || t >= (int) song.tracks.size() || t >= maxTracks) return false;
        return panelPref[t] != 0 ? panelPref[t] == 2 : song.tracks[(size_t) t].instrument == Instrument::drums;
    }
    void openPreferredPanel();
    void closeSteps();
    void syncStepSequencer();
    void closePianoRoll();

    // Tracks
    void setArmedTrack(int t);
    void cycleArmedTrack();
    void setTrackInstrument(int t, Instrument instrument);
    void openInstrumentPicker(int t);
    void showInstrumentList(InstrumentPicker& list, int t);   // fills `list` with the instruments for track t
    void setInstrumentDock(bool on, bool bottom = false, bool floating = false);   // the instrument list at the right, the bottom, or in a window of its own
    void refreshInstrumentDock();

    // Effects
    void showEffectsPopup(int track, int lane = -1);   // lane >= 0: that take lane's own effects
    void laneSetting(int t, int lane, int what);
    std::vector<EffectSlot>& fxList(int t, int lane);
    void closeEffectsPopup();
    void flashEffect(int slot, int lane);
    void refreshChains();                              // after an effect changed
    void moveEffect(int track, int from, int to, int lane);
    void layoutEffectsPopup();
    void toggleMixer();
    void toggleSound();                 // the knobs for the highlighted track
    void pinSound(bool pin, bool right = false, bool floating = false);   // docked, in a window of its own, or a popup again (pin false)

    // Undocked views as windows of their own (MainFloat.cpp).
    void syncFloating();
    void applyFloating();
    void closeFloating();
    juce::Rectangle<int> floatPlace(int which) const;   // 0 instruments, 1 Sound view, 2 Melodies / Beats
    struct FloatKeys : juce::KeyListener   // keys pressed in those windows work as in the main one
    {
        explicit FloatKeys(MainComponent& o) : owner(o) {}
        bool keyPressed(const juce::KeyPress& k, juce::Component*) override { return owner.keyPressed(k); }
        bool keyStateChanged(bool down, juce::Component*) override          { return owner.keyStateChanged(down); }
        MainComponent& owner;
    };
    FloatKeys floatKeys { *this };
    bool listFloat = false, soundFloat = false, melodiesFloat = false, floatSyncPending = false;
    juce::Rectangle<int> listPlace, soundPlace, melodyPlace;
    std::unique_ptr<FloatWindow> listWindow, soundWindow, melodyWindow;
    void placeSoundPopup();
    void confirmDeleteTrack(int track);
    int defaultClipFor(int track) const;
    void showNotesForTrack(int track);
    void endInstrumentTrial();
    void tryFavourite(const Track& sound, int t);   // the engine plays track t with this sound; the song stays as it is
    void endFavouriteTrial();
    bool favouriteTrial = false;
    // A plugin favourite being tried sits in the track's instrument slot; the track's own instance waits here.
    bool tryPlugin(const Track& sound, int t);   // false: it cannot be loaded
    void endPluginTrial();
    int trialPluginTrack = -1;
    std::string trialPluginId, trialPluginState;
    std::unique_ptr<juce::AudioPluginInstance> trialHeld;
    void openEffectPicker(int t, bool belowHeader = false, bool thenShowPanel = false, int lane = -1, bool pluginsOnly = false);
    void addEffect(int t, EffectType type, int lane = -1);
    void syncEffects();   // push every track's effect chain to the audio engine

    // VST3 plugins
    void setTrackVst(int t, const juce::PluginDescription& d);
    void addVstEffect(int t, const juce::PluginDescription& d);
    void syncInstrumentPlugins();
    void reusePlugins(Song& next);                 // before `next` replaces `song`: keep the plugins both use loaded
    bool applyPluginState(juce::AudioPluginInstance* plugin, const std::string& saved);   // false: nothing saved to apply
    void cachePlugin(const std::string& id, const std::string& state, std::unique_ptr<juce::AudioPluginInstance> plugin);
    std::unique_ptr<juce::AudioPluginInstance> takeCachedPlugin(const std::string& id, const std::string& state);
    void trimPluginCache();                        // lets go of plugins no open project needs any more
    void captureVstStates();                       // copy the live plugin states into `song` (before saving)
    void openPluginWindow(juce::AudioPluginInstance* plugin, const juce::String& key, const juce::String& title);
    void closePluginWindows();
    void openInstrumentPluginWindow(int t);

    // Clips
    void moveClip(int fromTrack, int clip, int toTrack, double newStart, int lane);
    void duplicateSelectedClip();
    void toggleLoopSelectedClip();
    void keepOnlySelectedTake();                                  // deletes the other clips that overlap the highlighted one (the other takes)
    bool hasOtherTakes() const;
    bool loopRange(double& lo, double& hi) const;                 // what the Loop button would repeat
    void updateLoop();
    void toggleLoop();
    void loopSection(int i);
    std::vector<std::vector<Note>> splitIntoPasses(const std::vector<Note>& virtualNotes, double lo, double length, int passes) const;
    void copySelectedClip();
    void cutSelectedClip();
    void pasteClip();
    void pasteAtClip(int track, int clip, bool into);
    void pasteClipAt(int track, int lane, double beat, bool moveOthers = false);   // at a right-clicked place of a lane
    void moveTrack(int from, int to);
    void combineSelectedClips();
    void showClipMenu();   // right-click on a clip
    void showLaneMenu(int track, int lane, double beat);
    void trimClip(int t, int clip, double newStart, double newEnd);
    Clip clipboardClip;
    std::vector<std::pair<int, Clip>> clipboardGroup;   // several clips copied together (track, clip); empty = just clipboardClip
    bool haveClipboardClip = false;
    int clipboardProjectKey = 0, lastProjectKey = 0;   // the tab the clips were copied in
    std::vector<Track> clipboardSources;                // ... and its tracks without their clips
    int clipboardTrack = -1;   // the track the clipboard clip was copied from
    void splitSelectedClip();
    double playbackEnd() const;
    // Section markers
    void addMarkerAt(double beat);
    void moveMarker(int i, double beat);
    void renameMarker(int i);
    void deleteMarker(int i);
    void repeatSectionOfMarker(int i, int times);
    void repeatSectionAtPlayhead(int times);
    void refreshRollIfShowing(int t, int clip);   // reload the roll if it shows this clip

    // Undo / redo (whole-song snapshots; mixer settings like level, mute and filter are not undone)
    void undo();
    void redo();
    void restoreSnapshot(Song s);
    void resetHistory();
    void addTrack();
    void deleteTrack(int t);
    void applyColours();   // widget colours from the current Palette theme
    void syncEngines();   // copy every track's settings into its synth and refresh the filter sliders
    bool tracksLocked() const { return sequencer.isRecording() || finalizePending || exporting; }

    // Projects
    static juce::File dataDir();
    static juce::File autosaveFile()    { return dataDir().getChildFile("autosave.dawproj"); }
    static juce::File sessionFile()     { return dataDir().getChildFile("session.json"); }          // which projects are open
    static juce::File projectBackup(int i) { return dataDir().getChildFile("backup_" + juce::String(i) + ".dawproj"); }   // unsaved changes of open project i
    juce::ThreadPool backupWriter { 1 };   // writes the backups: turning songs into text is slow enough to make the position line stutter
    void repaintChangedViews();             // Notes view and song dial
    juce::uint64 viewSig = 0;
    int viewSettle = 0;                     // ticks still redrawn after a change (notes fade out, views glide)
    bool backupDue = false;                 // the regular backup, put off while playing
    void saveSession(bool force = false);                                                                          // the open projects + backups of the unsaved ones
    juce::String lastSessionSig;
    unsigned editSerial = 0, backedUpSerial = 0, rollSerialSeen = 0, stepSerialSeen = 0;   // counts edits; the backup follows a second after the last one
    static juce::File lastProjectFile() { return dataDir().getChildFile("last_project.txt"); }
    juce::String projectTitle() const;
    bool writeProject(const juce::File& f);
    bool readProject(const juce::File& f);   // applies it to the app; false (and a message) on failure
    void applyProject(Song s);
    void rememberProject(const juce::File& f);
    bool doSave(const juce::File& f);
    void saveProject(bool saveAs, std::function<void()> then = {});
    void openProject();
    void openDemoSong();   // the web app's demo song, in a new tab
    // Cloud storage (MainCloud.cpp)
    static juce::String cloudServer();                       // the one selected in the File menu
    static void selectCloudServer(const juce::String&);
    static juce::String cloudLegacyServer();                 // of links stored without a server
    void cloudRequest(const juce::String& server, const juce::String& label, const juce::String& method, const juce::String& path, const juce::var& body, std::function<void(const Cloud::Reply&)> then);
    void cloudSignIn(const juce::String& server, std::function<void()> then, const juce::String& error = {});
    void cloudAccount();
    void cloudSave(bool quiet = false, std::function<void()> then = {});   // then: runs once it is stored
    void cloudSend(const juce::String& server, int base, bool quiet, std::function<void()> then);
    void storeCloudLink();                        // remembers which cloud project the current file belongs to
    static void writeCloudLink(const juce::File&, const Cloud::Link&);
    static Cloud::Link cloudLinkOf(const juce::File&);
    void cloudOpen();
    // "Copy sound" / "Paste sound" of a track or lane (also from one open project to another).
    void copySoundOf(int track, int lane);
    void pasteSoundTo(int track, int lane);
    std::optional<SongEdit::SoundCopy> soundClip;
    int lastPasteSerial = 0;
    void releaseTrackPlugins(int track);
    void applySound(const SongEdit::SoundCopy& sound, int track, int lane, bool keepMix, const juce::String& done);
    static constexpr int favouriteId = 10000;          // ids of the favourites in the instrument list
    std::vector<Favourite> favourites;                 // as last read from the file (when the list is shown)
    int favouritesRevision = 0;                        // counts changes, so that the docked list follows
    void saveAsFavourite(int track);                   // the track's sound, under a name asked for
    bool changeFavourites(const std::function<void(std::vector<Favourite>&)>& change);   // false: not stored
    void showFavouriteMenu(const juce::String& name);
    // Auto-save of projects that are stored in the cloud: does what Ctrl+S does, in the background.
    void autoSaveToCloud();
    void afterAutoSave(std::function<void()> then);   // runs `then` now, or once the running auto-save is done
    void noteCloudEdit()   { ++cloudSync.edits; cloudSync.behind = true; }
    bool cloudAutoSave = true;   // setting (File menu)
    CloudSync cloudSync;         // of the live project
    std::shared_ptr<std::atomic<bool>> autoSaveRunning = std::make_shared<std::atomic<bool>>(false);
    void cloudLoad(const juce::String& server, const juce::String& id, int rev, int latest);
    void newProject();
    // App settings (remembered between sessions in %APPDATA%\CustomDAW\settings.xml)
    void loadSettings();
    void saveSettingsIfChanged();
    juce::String settingsSnapshot() const;
    juce::String lastSettings;
    void openAudioSettings();
    void openMidiSettings();
    void choosePlugins();   // Settings > VST3 plugins > Enable or disable...
    void scanPlugins(bool full);
    bool manualScan = false;   // a scan the user asked for: report the result when it ends

    // MIDI learn
    void openMidiLearn();
    void loadMidiMap();
    void saveMidiMap() const;
    bool isBoundMessage(const juce::String& device, const juce::MidiMessage&) const;   // any thread
    void processControlMessage(const juce::String& device, const juce::String& deviceName, const juce::MidiMessage&);
    void applyContinuous(int action, float value01);
    void fireTrigger(int action);
    MidiBinding midiBindings[MidiLearn::numActions];
    mutable juce::CriticalSection bindingLock;
    std::atomic<int> learningAction { -1 };
    std::atomic<bool> monitorMidi { false };
    bool triggerDown[MidiLearn::numActions] {};
    juce::String lastMidiText;
    std::function<void()> learnRefresh;
    void loadMidiSettings();
    void saveMidiSettings() const;
    juce::StringArray disabledMidi;   // identifiers of MIDI inputs the user switched off
    void saveAudioState();
    struct AudioSaver : public juce::ChangeListener
    {
        explicit AudioSaver(MainComponent& o) : owner(o) {}
        void changeListenerCallback(juce::ChangeBroadcaster*) override { owner.saveAudioState(); }
        MainComponent& owner;
    };
    AudioSaver audioSaver { *this };
    void exportMidi();
    void exportWav();
    bool writeMidiFile(const juce::File& f) const;
    bool renderWavFile(const juce::File& f);
    double songEndBeat() const;
    void confirmDiscard(std::function<void()> proceed);
    void restoreLastSession();

    // Order matters: the song and engine must outlive the components that reference them.
    Song song;
    Sequencer sequencer;
    juce::AudioDeviceManager deviceManager;
    // The load meter in the status row: the highest share of the audio deadline used in the last second, and the dropouts.
    void updateCpuMeter();
    float cpuPeak = 0.0f;
    int cpuPercent = 0, dropouts = 0;
    juce::uint32 cpuShownMs = 0;
    juce::AudioSourcePlayer player;
    MelodyPreview melodyPreview;          // listening to a kept melody, beside the project
    juce::AudioSourcePlayer previewPlayer;

    juce::String statusMessage;               // a short message in the status row (MIDI controller found / disconnected)
    juce::uint32 statusMessageUntilMs = 0;    // ... shown for 5 seconds
    juce::uint32 silentNoticeUntilMs = 0;        // the "nothing to play" notice goes away by itself
    NoticeBar notices;   // messages below the transport buttons
    void updateNotices();
    void toggleVirtualKeyboard() { setVirtualKeyboard(!virtualKeyboard); }   // checks what is worth telling the user (no MIDI input, no audio device ...)
    TimelineComponent timeline { song, sequencer };
    juce::TooltipWindow tooltipWindow { this, 600 };
    PianoRollComponent pianoRoll { song, sequencer };
    bool pianoRollOpen = false;
    StepSequencer stepSeq { song, sequencer };
    bool stepsOpen = false;
    int lastStepSig = -1;
    int clickRollTrack = -1, clickRollClip = -1;   // clip the roll showed before the current click
    juce::uint32 lastSelectMs = 0;
    LoadingSpinner loadingSpinner;
    PluginHost pluginHost;
    struct CachedPlugin { std::string id, state; std::unique_ptr<juce::AudioPluginInstance> plugin; };
    std::vector<CachedPlugin> pluginCache;   // loaded, but not used by the project on screen (another open one does)
    std::string loadedInstrId[maxTracks];                 // plugin currently loaded per track ("" = none)
    bool failedInstr[maxTracks] {};                       // loading failed; don't retry until the plugin scan finishes
    int loadedFxKey[maxTracks][maxEffects] {};            // Song slot key of the plugin currently loaded in each effect slot
    int failedFxKey[maxTracks][maxEffects] {};
    int nextFxKey = 1;
    std::map<juce::String, std::unique_ptr<PluginWindow>> pluginWindows;   // declared after the sequencer: destroyed before it
    // "Melodies for inspiration": kept clips and their panel, docked right or at the bottom.
    std::vector<Melody> melodies;
    MelodiesPanel melodyPanel { melodies };
    PanelGrip melodyGrip;
    bool melodiesOpen = false, melodiesRight = true;
    int melodyW = 300, melodyWAtDragStart = 300;
    void showMelodies(bool open);
    bool saveMelodies(const juce::StringArray& removed = {}, const juce::StringArray& rewritten = {});   // false: not saved (the user was told)
    void reloadMelodies();                // the list as the file has it now; the start markers stay
    int melodyIndex(const juce::String& id) const;               // -1: not (or no longer) in the list
    void addSelectionToMelodies(bool asBeats = false);
    void addMelody(int index, int track, int lane, double beat);
    void renameMelody(int index);
    void setMelodyCategory(int index, const juce::String& category);
    void askMelodyCategory(int index);
    void deleteMelody(int index);
    void previewMelody(int index);        // play it, or stop it if it is the one playing
    void playMelody(int index);           // from its start marker
    void stopMelodyPreview();
    // While signed in, the collection is kept the same as the one in the cloud (MainCloud.cpp).
    void syncMelodies();                  // called from the timer: does it when it is due
    void syncMelodiesSoon(int ms = 0);
    juce::int64 melodySyncAt = juce::Time::currentTimeMillis() + 3000;
    std::shared_ptr<std::atomic<bool>> melodySyncRunning = std::make_shared<std::atomic<bool>>(false);
    bool melodySyncWarned = false;        // a failure was already reported
    // The melody recorder: a one-track popup of its own.
    MelodyRecorder melodyRecorder;
    juce::AudioSourcePlayer recorderPlayer;
    MelodyRecorderPanel recorderPanel { melodyRecorder };
    juce::uint32 mKeyDownMs = 0;    // M is held: short it mutes, long it opens the melody recorder
    bool mLongFired = false;
    juce::uint32 recorderKeyMs = 0;   // when R last came in while the recorder was open
    std::atomic<bool> recorderOpen { false };
    void openMelodyRecorder();
    void closeMelodyRecorder(bool keepQuestion = true);
    void recorderRecord(bool append = true);   // record (more of the take, or a new one), or stop
    void recorderPlay();     // play the take, or stop
    void saveRecordedMelody();
    void editMelody(int index);           // in the recorder
    void showMelodyRecorder(Track sound, int pluginTrack = -1);   // pluginTrack: whose plugin it may play
    bool placeClip(const Track& sound, Clip clip, int track, int lane, double beat);
    // The Beat builder (MainBeat.cpp).
    BeatMaker beatMaker;
    juce::AudioSourcePlayer beatPlayer;
    BeatBuilderPanel beatPanel { beatMaker };
    std::atomic<bool> beatOpen { false };
    void openBeatBuilder();
    bool showBeatBuilder(Track sound);
    void beatShown(const juce::String& title, const juce::String& addTip);
    void editBeatClip(int track, int clip);   // a drum clip of the project
    void editBeat(int index);                 // one of "Beats for inspiration"
    void keepBeat();
    void toggleInspiration(bool beats);
    int beatTrack = -1, beatClip = -1, beatSavedRevision = 0;
    juce::String beatEditId;
    void closeBeatBuilder(bool keepQuestion = true);
    void addBeat();
    juce::String recorderEditId;          // of the melody being edited
    void chooseRecorderInstrument(int id);
    static std::vector<InstrumentPicker::Item> builtInInstruments();

    InstrumentPicker picker;
    InstrumentPicker dock;            // the same list, docked
    int dockW = InstrumentPicker::dockWidth;   // dragged at its left edge
    bool instrumentDock = false;
    bool instrumentDockBottom = false;   // docked at the bottom, not at the right
    int dockH = 350, dockHAtDragStart = 350;
    PanelGrip dockGrip;                  // at the top of the list docked at the bottom
    bool instrumentDockClosed = false;   // docked, but closed with its x: the instrument name or I brings it back
    void closeInstrumentDock();
    juce::String dockShown;           // what it was filled for
    EffectsPanel fxPanel { song };
    EffectsPanel soundChain { song };             // the advanced effects view inside the Sound panel
    bool fxOpen = false;            // the effects popup is showing
    bool fxJustOpened = false;
    MixerPanel mixer { song, sequencer };
    std::vector<std::pair<int, float>> heldAtRecStart;   // keys already down when recording started (pitch, velocity)
    SoundPanel soundPanel;
    int soundLane = -1, soundLaneTrack = -1;   // the Sound view shows a take lane instead of the track (-1: the track)
    Track laneSound;                            // stand-in the Sound view edits for a lane
    int shownSoundLane() const;
    int soundTrack = -1;                        // the Sound view follows a clicked clip to this track (-1: the highlighted one)
    int shownSoundTrack() const;
    void followSound(int t, int lane);
    void openLaneSound(int t, int lane);
    void unfollowSound() { soundTrack = soundLane = -1; }   // back to the highlighted track (numbers changed, view closed)
    void laneSoundEdited(const juce::String& key);
    bool soundOpen = false;
    bool soundSide = false;             // docked at the right (soundPinned too), scrolled by soundScroll
    juce::Viewport soundScroll;
    juce::Rectangle<int> soundFrame;    // its border in the window
    void hostSoundPanel();
    bool soundPinned = false;           // at the bottom of the window; otherwise a popup that a click outside closes
    bool soundJustOpened = false;
    bool mixerOpen = false;
    CakeDial dial { song, sequencer };
    float meterLevels[maxTracks] {};
    float masterMeter = 0.0f;
    int mixerH = 270;              // height of the mixer panel (drag its top edge)
    PanelGrip grip;                // thin handle on the top edge of the notes / steps panel: drag to change its height
    PanelGrip sideGrip;            // between the instrument list and the Sound view when both are docked right
    PanelGrip listGrip, soundGrip; // at the left edges of the two views docked right: drag to change the width
    int columnWAtDragStart = 0;
    int sideSoundH = 0, sideSoundAtDragStart = 0;   // height of the Sound view there (0: as high as it needs, up to 3/5)
    BottomTabs tabs;               // Notes | Effects tab strip above the bottom panel
    int bottomH = 280;             // height of the bottom panel incl. tab strip (dragged by the user)
    int bottomHAtDragStart = 280;
    int pickerTrack = -1;            // the track whose instrument the picker is choosing
    bool pickerJustOpened = false;   // set while the click that opened the picker is still being dispatched

    Song committed;                    // the song as of the last published edit
    std::vector<Song> undoStack, redoStack;

    int armedTrack = 0;     // receives live MIDI; new recordings go here
    int recTrack = 0;
    // Chord mode: one key plays a whole chord (triad + 7th) of the armed track's key.
    juce::TextButton chordButton { "Chords" };
    std::atomic<bool> chordMode { false };
    std::atomic<int> chordScaleMask { 0xAB5 };   // bit per pitch class of the key's scale (C major)
    int chordKeyTonic = 0;                       // key used when the armed track has no notes yet
    bool chordKeyMinor = false;
    juce::CriticalSection chordLock;
    std::vector<int> chordHeld[128];             // pressed key -> notes that sound for it
    // Key lock: live notes outside the chosen key are moved to the nearest note of the key.
    juce::TextButton keyButton { "Key: off" }, timeSigButton { "4/4" }, mixerButton { "Mixer" };
    std::atomic<int> keyLockMask { 0 };          // 0 = off, else one bit per pitch class
    int keyLockIndex = -1;                       // -1 off, 0..11 major, 12..23 minor
    // Virtual keyboard: the computer keys play notes (A S D F G H J K L = white keys, W E T Y U O P = black keys, Z / X = octave).
    ClipSoundPanel clipPanel;                    // at the right edge of the track view
    bool clipPanelOpen = false;
    VirtualKeyboardBar vkBar;                    // the on-screen piano (visible while the virtual keyboard is on)
    void syncVkBar();
    int vkKeys = 25;                             // keys on the on-screen piano (25 .. 88, set in the MIDI settings)
    void loadVkKeys();
    void setVkKeys(int n);
    void showMidiMenu();
    bool virtualKeyboard = false;
    int vkOctave = 0;                            // shift in octaves (-3 .. +3) from middle C
    std::map<int, int> vkHeld;                   // key code -> note that sounds while the key is down
    int vkNoteFor(const juce::KeyPress& k) const;   // -1 when the key is not a piano key
    void setVirtualKeyboard(bool on);
    void releaseVirtualKeys();
    int keyHeld[128] {};                         // key pressed -> note that actually sounds (-1 none)
    void setKeyLock(int index);
    void showKeyLockMenu();
    void showTimeSigMenu();
    void updateChordScale();
    void toggleChordMode();
    bool trackActive = true;                     // false: no track is highlighted (all play, no recording)
    unsigned soloedLanes[maxTracks] = {};        // take lanes soloed by a long press (not saved): bit n = lane n
    bool soloed[maxTracks] = {};                 // tracks the user soloed with the S buttons (not saved); only these play
    size_t soloTrackCount = 0;                   // track count when the solos were set (indices shift when it changes)
    void setTrackSolo(int t, bool on);
    std::pair<int, int> clipSolo { -1, -1 };      // middle click on a clip: only that clip is played, until playback stops
    void clearClipSolo();
    std::vector<std::pair<int, int>> lastSolo;   // the highlighted clips (the Loop button repeats them); they do not affect playback
    // With Loop on those are kept as they were when it was switched on, and followed through edits.
    std::vector<SongEdit::ClipMark> loopMarks;
    std::vector<std::pair<int, int>> loopMarked;   // lastSolo as the marks were last taken from it
    int loopMarkProject = -1;
    void followLoopClips();
    // Loop set on a whole track (lane -1) or one take lane: it keeps repeating whatever clips that holds. 0: not set.
    int loopTag = 0, loopTagLane = -1, lastLoopTag = 0;
    int loopedTrack() const;
    int trackForLoop() const;
    int laneForLoop(int track) const;   // the take lane (from the second on) that is meant; -1: the whole track
    bool loopButtonLit() const;
    void toggleLoopScope(int track, int lane);
    double stopAtBeat = -1.0;          // playback stops here (end of the selected clip), -1 = off
    bool wasPlayingForStop = false;
    FlatLook flatLook;   // must outlive the controls that use it
    juce::TextButton playButton { "Play" }, recButton { "Rec" }, clickButton { "Metronome" }, loopButton { "Loop" }, quantizeButton { "Quantize" };
    juce::TextButton followLineButton { "Follow line" }, followClipButton { "Follow clip" };   // left of the transport
    // Menu bar at the top of the window (File / Edit / Track / Transport / View).
    struct AppMenu : public juce::MenuBarModel
    {
        explicit AppMenu(MainComponent& o) : owner(o) {}
        juce::StringArray getMenuBarNames() override;
        juce::PopupMenu getMenuForIndex(int index, const juce::String& name) override;
        void menuItemSelected(int itemID, int topLevelMenuIndex) override;
        MainComponent& owner;
    };
    AppMenu appMenu { *this };
    juce::MenuBarComponent menuBar { &appMenu };
    bool quantizeRec = false;   // snap recorded notes to the grid when the take ends
    int quantizeIndex = 2;      // 0..3 = 1/4, 1/8, 1/16, 1/32
    void updateQuantizeButton();
    bool followLine = false;   // setting: the views scroll with the position line, which stays in the middle
    bool followClip = false;   // setting: Notes / Steps show the clip of the selected track that is playing
    void setFollow(bool line, bool clip);
    // A loop range of its own (beat-number menu), and looping single notes on their own.
    void setLoopMark(double beat, int what);
    void startNoteLoop(int track, int clip, const std::vector<int>& notes);
    void stopNoteLoop();
    void dropLoopedMarks();
    bool noteRange(double& lo, double& hi) const;
    std::shared_ptr<const Song> playbackSong() const;   // what the engine plays: the song, or only the looped notes of it
    void showLoopMarks();
    double markFrom = -1.0, markTo = -1.0;
    int markProject = -1;
    bool noteLoop = false;
    void followPlayingClip();
    std::pair<int, int> followedClip { -1, -1 };   // where "Follow clip" last went: it only moves on when this changes
    bool colourPerTrack = false;   // setting: tracks without a colour of their own get the palette colours one after another
    void refreshAutoColours();
    bool countIn = false;   // one-bar count-in before recording starts
    juce::Slider bpmSlider;
    juce::Label positionLabel;

    std::vector<std::unique_ptr<juce::MidiInput>> inputs;
    std::shared_ptr<LaunchkeyDevice> launchkey;
    juce::String deviceNames;
    int tick = 0;

    juce::File currentFile;   // empty = untitled
    juce::String projectName; // the name of an untitled project (only after renaming it)
    Cloud::Link cloudLink;    // where the project is stored in the cloud (empty = nowhere)
    juce::String baseName() const { return currentFile != juce::File() ? currentFile.getFileNameWithoutExtension() : projectName.isNotEmpty() ? projectName : juce::String("Untitled"); }
    void renameProject(int index, const juce::String& newName);
    std::vector<OpenProject> projects = std::vector<OpenProject>(1);
    int activeProject = 0;
    ProjectTabs projectTabs;
    bool dirty = false;
    juce::String shownTitle;
    std::unique_ptr<juce::FileChooser> chooser;
    bool exporting = false;                       // a WAV / MIDI export is running in the background (the UI is blocked by the overlay)
    std::unique_ptr<juce::Component> busyOverlay;
    std::unique_ptr<juce::Thread> exportJob;
    void runExport(const juce::String& title, std::function<bool()> work, std::function<void(bool)> done);

    // Recording state (message thread)
    std::vector<RecEvent> recBuffer;
    double recStartBeat = 0.0, recEndBeat = 0.0;
    bool loopActive = false;                           // the loop is switched on and has something to repeat
    bool loopEnabled = false;                          // loop playback (and loop recording: every pass becomes a take)
    bool recLooping = false;                           // the running / last recording was a loop recording ...
    double recLoopLo = 0.0, recLoopHi = 0.0;           // ... over this range
    int recCommittedPasses = 0;                        // loop passes already turned into take clips while recording
    int recPasses = 0;                                 // loop wraps during that recording
    bool finalizePending = false;
    double finalizeAtMs = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
