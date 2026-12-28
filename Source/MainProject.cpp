// Open / save / new project, autosave, restoring the last session, app settings
#include "MainComponent.h"
#include "MainCommon.h"
#include "../engine/SongEdit.h"
#include "DemoSong.h"

juce::File MainComponent::dataDir()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW");
}

juce::String MainComponent::projectTitle() const
{
    const auto name = baseName();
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
    endInstrumentTrial();
    unfollowSound();
    recBuffer.clear();
    closePluginWindows();
    reusePlugins(s);
    song = std::move(s);

    // A different project: nothing of the old one stays selected or open.
    if (pianoRollOpen)
        closePianoRoll();
    if (stepsOpen)
        closeSteps();
    timeline.selectedClip = -1;
    timeline.extraSel.clear();
    timeline.selectedClipTrack = 0;

    sequencer.setSong(playbackSong());
    sequencer.setPositionBeats(0.0);

    bpmSlider.setValue(song.bpm, juce::dontSendNotification);
    setKeyLock(song.keyLock);   // every project has its own key
    armedTrack = 0;
    trackActive = true;
    timeline.armedTrack = 0;
    sequencer.setArmedTrack(0);
    syncEngines();
    trimPluginCache();
    resetHistory();
    timeline.resetView();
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
    if (currentFile != juce::File() && currentFile != f)
        cloudLink = {};   // a copy under another name has its own life
    currentFile = f;
    projectName = {};
    dirty = false;
    rememberProject(f);
    storeCloudLink();
    rememberView();   // under its (perhaps new) name
    return true;
}

void MainComponent::saveProject(bool saveAs, std::function<void()> then)
{
    // What is stored in the cloud too is uploaded after the file; a project that is only there stays there until "Save as".
    if (!saveAs && currentFile == juce::File() && cloudLink.id.isNotEmpty())
    {
        cloudSave(true, then);
        return;
    }
    if (!saveAs && currentFile != juce::File())
    {
        if (!doSave(currentFile))
            return;
        if (cloudLink.id.isNotEmpty())
            cloudSave(true, then);
        else if (then)
            then();
        return;
    }

    const auto start = currentFile != juce::File()
        ? currentFile
        : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(juce::File::createLegalFileName(baseName()) + ".dawproj");
    chooser = std::make_unique<juce::FileChooser>("Save project", start, "*.dawproj");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this, then](const juce::FileChooser& fc)
                         {
                             auto f = fc.getResult();
                             if (f == juce::File())
                                 return;
                             if (!doSave(f.withFileExtension("dawproj")))
                                 return;
                             if (cloudLink.id.isNotEmpty())
                                 cloudSave(true, then);
                             else if (then)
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
        "Save changes to \"" + baseName() + "\"?",
        "Save", "Don't save", "Cancel", this,
        juce::ModalCallbackFunction::create([this, proceed](int result)
        {
            if (result == 1)      saveProject(false, proceed);
            else if (result == 2) proceed();
        }));
}

// Opens a project in a new tab (or switches to it when it is already open).
void MainComponent::openProject()
{
    chooser = std::make_unique<juce::FileChooser>("Open project", currentFile != juce::File()
                                                      ? currentFile
                                                      : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
                                                  "*.dawproj");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc)
                         {
                             const auto f = fc.getResult();
                             if (f == juce::File())
                                 return;
                             if (f == currentFile)
                                 return;   // it is the one on screen
                             for (int i = 0; i < (int) projects.size(); ++i)
                                 if (i != activeProject && projects[(size_t) i].file == f)
                                 {
                                     switchProject(i);
                                     return;
                                 }
                             Song s;
                             if (!f.existsAsFile() || !ProjectFile::fromJson(f.loadFileAsString(), s))
                             {
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Cannot open project",
                                                                        "\"" + f.getFileName() + "\" is not a valid project file.");
                                 return;
                             }
                             addProject(std::move(s), f, false);
                             rememberProject(f);
                         });
}

void MainComponent::openDemoSong()
{
    Song s;
    if (!ProjectFile::fromJson(demoSongJson, s))
        return;
    addProject(std::move(s), juce::File(), false, true);
    projectName = "Demo song";
    refreshProjectTabs();
}

// ---- Several open projects (tabs) -----------------------------------------------------------------------------

int MainComponent::activeProjectKey()
{
    auto& p = projects[(size_t) activeProject];
    if (p.key == 0)
        p.key = ++lastProjectKey;
    return p.key;
}

juce::var MainComponent::captureView() const
{
    auto* v = new juce::DynamicObject();
    v->setProperty("trackHeight", timeline.trackHeight);
    v->setProperty("zoom", timeline.getPpb());
    v->setProperty("scroll", timeline.getViewStart());
    v->setProperty("scrollY", timeline.getScrollY());
    v->setProperty("rollZoomX", pianoRoll.getZoomX());
    v->setProperty("rollRowH", pianoRoll.getRowZoom());
    v->setProperty("stepCellW", stepSeq.getCellW());
    v->setProperty("stepRowH", stepSeq.getRowH());
    v->setProperty("track", armedTrack);
    return juce::var(v);
}

void MainComponent::applyView(const juce::var& v)
{
    if (! v.isObject())
        return;   // never looked at: the zoom and height stay as they are
    timeline.setTrackHeight((int) v.getProperty("trackHeight", timeline.trackHeight));
    timeline.setPpb((double) v.getProperty("zoom", timeline.getPpb()));
    pianoRoll.setZoom((double) v.getProperty("rollZoomX", pianoRoll.getZoomX()), (int) v.getProperty("rollRowH", pianoRoll.getRowZoom()));
    stepSeq.setZoom((int) v.getProperty("stepCellW", stepSeq.getCellW()), (int) v.getProperty("stepRowH", stepSeq.getRowH()));
    if (! song.tracks.empty())
        setArmedTrack(juce::jlimit(0, (int) song.tracks.size() - 1, (int) v.getProperty("track", 0)));
    timeline.setScroll((double) v.getProperty("scroll", 0.0), (int) v.getProperty("scrollY", 0));   // (after the track: selecting one may scroll to it)
}

// What a project is recognised by when it is opened again: its file, else its cloud project (a new song has neither).
static juce::String viewKey(const juce::File& file, const Cloud::Link& link)
{
    if (file != juce::File())
        return juce::String::toHexString(file.getFullPathName().hashCode64());
    return link.id.isNotEmpty() ? "cloud-" + link.id : juce::String();
}

juce::var MainComponent::rememberedView(const juce::File& file, const Cloud::Link& link)
{
    if (! views.isObject())
    {
        views = juce::JSON::parse(dataDir().getChildFile("views.json").loadFileAsString());
        if (! views.isObject())
            views = juce::var(new juce::DynamicObject());
    }
    const auto key = viewKey(file, link);
    return key.isEmpty() ? juce::var() : views.getProperty(juce::Identifier(key), {});
}

void MainComponent::rememberView(const juce::File& file, const Cloud::Link& link, const juce::var& view)
{
    const auto key = viewKey(file, link);
    if (key.isEmpty() || ! view.isObject() || juce::JSON::toString(rememberedView(file, link)) == juce::JSON::toString(view))
        return;
    views.getDynamicObject()->setProperty(juce::Identifier(key), view);
    dataDir().createDirectory();
    dataDir().getChildFile("views.json").replaceWithText(juce::JSON::toString(views));
}

void MainComponent::rememberView()
{
    if (! switchingProject)
        rememberView(currentFile, cloudLink, captureView());
}

void MainComponent::storeActiveProject(bool leaving)
{
    captureVstStates();
    auto& p = projects[(size_t) activeProject];
    p.song = song;
    if (leaving)   // another project is loaded next: up to a hundred copies of the song need not be copied again
    {
        p.committed = std::move(committed);
        p.undo = std::move(undoStack);
        p.redo = std::move(redoStack);
    }
    else
    {
        p.committed = committed;
        p.undo = undoStack;
        p.redo = redoStack;
    }
    p.file = currentFile;
    p.name = projectName;
    p.dirty = dirty;
    p.position = sequencer.getPositionBeats();
    p.cloud = cloudLink;
    p.sync = cloudSync;
    p.view = captureView();
    rememberView();
}

void MainComponent::loadProjectState(int index)
{
    const juce::ScopedValueSetter<bool> switching(switchingProject, true);
    activeProject = index;
    applyProject(projects[(size_t) index].song);
    auto& p = projects[(size_t) index];   // (only now: a plugin that loads may run messages meanwhile)
    undoStack = std::move(p.undo);   // (the tab gets them back when it is left again)
    redoStack = std::move(p.redo);
    committed = std::move(p.committed);
    currentFile = p.file;
    projectName = p.name;
    dirty = p.dirty;
    cloudLink = p.cloud;
    cloudSync = p.sync;
    if (p.position > 0.0)
        sequencer.setPositionBeats(p.position);
    applyView(p.view.isObject() ? p.view : rememberedView(p.file, p.cloud));
    autosaveFile().deleteFile();   // the backup belonged to the project that was on screen before
    refreshProjectTabs();
}

void MainComponent::switchProject(int index)
{
    if (index < 0 || index >= (int) projects.size() || index == activeProject)
        return;
    const LoadingSpinner::Scope spinning(loadingSpinner, *this);   // (from the start: reading the old plugins' settings takes a while too)
    storeActiveProject(true);
    loadProjectState(index);
}

bool MainComponent::replaceableTab() const
{
    if (currentFile != juce::File() || dirty)
        return false;
    for (const auto& t : song.tracks)
        if (!t.clips.empty())
            return false;
    return true;
}

void MainComponent::addProject(Song s, const juce::File& f, bool isDirty, bool forceNewTab)
{
    const LoadingSpinner::Scope spinning(loadingSpinner, *this);
    if (forceNewTab || !replaceableTab())
    {
        storeActiveProject(true);
        projects.emplace_back();
        activeProject = (int) projects.size() - 1;
    }
    const juce::ScopedValueSetter<bool> switching(switchingProject, true);
    projects[(size_t) activeProject].key = 0;   // a reused empty tab now holds another project
    projects[(size_t) activeProject].view = juce::var();
    applyProject(std::move(s));
    currentFile = f;
    projectName = {};
    cloudLink = f == juce::File() ? Cloud::Link() : cloudLinkOf(f);
    cloudSync = {};
    dirty = isDirty;
    applyView(rememberedView(f, cloudLink));
    autosaveFile().deleteFile();
    refreshProjectTabs();
}

void MainComponent::closeProject(int index)
{
    if (index < 0 || index >= (int) projects.size())
        return;
    if (*autoSaveRunning)   // it updates the tab and its file: closing comes after that
    {
        afterAutoSave([this, index] { closeProject(index); });
        return;
    }
    if (index != activeProject)
        switchProject(index);   // what is closed is shown first (and can be saved)
    confirmDiscard([this, index]
    {
        rememberView();   // for when it is opened again
        projects.erase(projects.begin() + index);
        if (projects.empty())
            projects.emplace_back();   // there is always one project: an empty one
        loadProjectState(juce::jmin(index, (int) projects.size() - 1));
    });
}

void MainComponent::moveProject(int from, int to)
{
    const int n = (int) projects.size();
    if (from < 0 || from >= n || to < 0 || to >= n || from == to)
        return;
    storeActiveProject();   // so the parked copy of the live project is current while the order changes
    auto moved = std::move(projects[(size_t) from]);
    projects.erase(projects.begin() + from);
    projects.insert(projects.begin() + to, std::move(moved));
    if (activeProject == from)                       activeProject = to;
    else if (from < activeProject && to >= activeProject) --activeProject;
    else if (from > activeProject && to <= activeProject) ++activeProject;
    refreshProjectTabs();
}

// Copies the highlighted clip(s) into another open project: same track number (the last track if there are fewer) and the same position.
void MainComponent::copyClipsToProject(int target)
{
    if (target < 0 || target >= (int) projects.size() || target == activeProject)
        return;
    const auto sel = timeline.allSelected();
    std::vector<std::pair<int, Clip>> copies;
    for (const auto& pr : sel)
        if (SongEdit::validClip(song, pr.first, pr.second))
            copies.emplace_back(pr.first, song.tracks[(size_t) pr.first].clips[(size_t) pr.second]);
    if (copies.empty())
        return;
    auto& p = projects[(size_t) target];
    p.undo.push_back(p.committed);   // undo in that project takes them out again
    for (const auto& [track, clip] : copies)
    {
        const int t = juce::jmin(track, (int) p.song.tracks.size() - 1);
        SongEdit::pasteClip(p.song, clip, t, clip.start);
    }
    p.committed = p.song;
    p.redo.clear();
    p.dirty = true;
    ++p.sync.edits;
    p.sync.behind = true;
    refreshProjectTabs();
}

// Renames a project: a saved one gets a new file name (the file is renamed), an untitled one just a name (used when it is saved).
void MainComponent::renameProject(int index, const juce::String& newName)
{
    if (index < 0 || index >= (int) projects.size())
        return;
    const auto name = juce::File::createLegalFileName(newName.trim()).trim();
    if (name.isEmpty())
        return;
    const bool live = index == activeProject;
    juce::File& file = live ? currentFile : projects[(size_t) index].file;
    if (file != juce::File())
    {
        if (name == file.getFileNameWithoutExtension())
            return;
        const auto target = file.getSiblingFile(name + ".dawproj");
        if (target.exists())
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Cannot rename project", "There is a project named \"" + name + "\" in that folder already.");
            return;
        }
        if (file.existsAsFile() && !file.moveFileTo(target))
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Cannot rename project", "The file \"" + file.getFileName() + "\" could not be renamed.");
            return;
        }
        writeCloudLink(file, {});   // the link moves with the file
        writeCloudLink(target, live ? cloudLink : projects[(size_t) index].cloud);
        file = target;
        rememberProject(target);
        rememberView(target, live ? cloudLink : projects[(size_t) index].cloud, live ? captureView() : projects[(size_t) index].view);
    }
    else
        (live ? projectName : projects[(size_t) index].name) = name;
    refreshProjectTabs();
    saveSession();
}

void MainComponent::refreshProjectTabs()
{
    std::vector<ProjectTabs::Tab> tabs;
    int untitled = 0;
    for (int i = 0; i < (int) projects.size(); ++i)
    {
        const bool live = i == activeProject;
        const auto& file = live ? currentFile : projects[(size_t) i].file;
        ProjectTabs::Tab t;
        const auto& named = live ? projectName : projects[(size_t) i].name;
        if (file == juce::File() && named.isNotEmpty())
            t.name = named;
        else if (file == juce::File())
        {
            ++untitled;
            t.name = untitled > 1 ? "Untitled " + juce::String(untitled) : juce::String("Untitled");
        }
        else
            t.name = file.getFileNameWithoutExtension();
        t.dirty = live ? dirty : projects[(size_t) i].dirty;
        tabs.push_back(std::move(t));
    }
    projectTabs.setTabs(std::move(tabs), activeProject);
}

juce::String MainComponent::settingsSnapshot() const
{
    juce::String v;
    for (int x : { sequencer.isMetronomeOn() ? 1 : 0, countIn ? 1 : 0, colourPerTrack ? 1 : 0, followLine ? 1 : 0, followClip ? 1 : 0, cloudAutoSave ? 1 : 0, quantizeRec ? 1 : 0, quantizeIndex, mixerOpen ? 1 : 0, soundPinned ? 1 : 0, soundSide ? 1 : 0, instrumentDock ? 1 : 0, instrumentDockClosed ? 1 : 0, instrumentDockBottom ? 1 : 0, dockH, sideSoundH, melodiesOpen ? 1 : 0, melodiesRight ? 1 : 0, melodyPanel.beats ? 1 : 0, melodyW, soundOpen && soundPinned ? 1 : 0, pianoRoll.getSnapIndex(), pianoRoll.getCloseGap() ? 1 : 0, pianoRoll.getAskedAboutGap() ? 1 : 0, armedTrack, bottomH, timeline.getHeaderWidth(), dockW, clipPanel.panelWidth, (int) (sequencer.getClickStep() * 100), keyLockIndex, Palette::currentTheme, Palette::uiPercent, Palette::fontPercent, timeline.trackHeight, (int) (timeline.getPpb() * 100), (int) (pianoRoll.getZoomX() * 100), pianoRoll.getRowZoom(), stepSeq.getCellW(), stepSeq.getRowH(), stepsOpen ? 2 : pianoRollOpen ? 1 : 0, pianoRoll.getContextMode(), (int) (timeline.getViewStart() * 100), timeline.getScrollY(), (int) (pianoRoll.getViewStart() * 100), pianoRoll.getTopPitch(), (int) (stepSeq.getScrollStep() * 100), stepSeq.getScrollRow(), listFloat ? 1 : 0, soundFloat ? 1 : 0, melodiesFloat ? 1 : 0 })
        v << x << ",";
    for (int i = 0; i < 3; ++i)
        v << floatPlace(i).toString() << ",";
    return v;
}

void MainComponent::loadSettings()
{
    const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/settings.xml");
    if (auto xml = juce::XmlDocument::parse(file))
    {
        sequencer.setMetronome(xml->getBoolAttribute("metronome", true));
        countIn = xml->getBoolAttribute("countIn", false);
        colourPerTrack = xml->getBoolAttribute("colourPerTrack", false);
        refreshAutoColours();
        cloudAutoSave = xml->getBoolAttribute("cloudAutoSave", true);
        setFollow(xml->getBoolAttribute("followLine", false), xml->getBoolAttribute("followClip", false));
        quantizeRec = xml->getBoolAttribute("quantizeRec", false);
        sequencer.setClickStep(xml->getDoubleAttribute("clickStep", 1.0));
        quantizeIndex = juce::jlimit(0, 3, xml->getIntAttribute("quantizeGrid", 2));
        pianoRoll.setSnapIndex(xml->getIntAttribute("pianoSnap", 2));
        pianoRoll.setCloseGap(xml->getBoolAttribute("closeGap", false));
        pianoRoll.setAskedAboutGap(xml->getBoolAttribute("gapAsked", false));   // the Ripple question is only ever asked once
        bottomH = juce::jlimit(150, 900, xml->getIntAttribute("bottomHeight", 280));
        const int headerWidth = xml->getIntAttribute("headerWidth", 0);
        timeline.setHeaderWidth(headerWidth == 216 ? 0 : headerWidth);   // (216 was the narrowest before: it becomes the narrowest now)
        instrumentDock = xml->getBoolAttribute("instrumentDock", false);
        instrumentDockBottom = xml->getBoolAttribute("instrumentDockBottom", false);
        dockH = juce::jlimit(160, 900, xml->getIntAttribute("dockHeight", 350));
        dockW = juce::jlimit(InstrumentPicker::minDockWidth, InstrumentPicker::maxDockWidth, xml->getIntAttribute("dockWidth", InstrumentPicker::dockWidth));
        sideSoundH = juce::jmax(0, xml->getIntAttribute("sideSoundHeight", 0));
        instrumentDockClosed = xml->getBoolAttribute("instrumentDockClosed", false);
        listFloat = xml->getBoolAttribute("instrumentFloat", false);
        melodiesFloat = melodyPanel.floating = xml->getBoolAttribute("melodiesFloat", false);
        listPlace = juce::Rectangle<int>::fromString(xml->getStringAttribute("instrumentWindow"));
        soundPlace = juce::Rectangle<int>::fromString(xml->getStringAttribute("soundWindow"));
        melodyPlace = juce::Rectangle<int>::fromString(xml->getStringAttribute("melodiesWindow"));
        melodiesRight = xml->getBoolAttribute("melodiesRight", true);
        melodyPanel.showKind(xml->getBoolAttribute("melodiesBeats", false));
        melodyW = juce::jlimit(230, 700, xml->getIntAttribute("melodiesWidth", 300));
        if (xml->getBoolAttribute("melodiesOpen", false))
            showMelodies(true);
        clipPanel.panelWidth = juce::jlimit(ClipSoundPanel::minWidth, ClipSoundPanel::maxWidth, xml->getIntAttribute("clipPanelWidth", 316));
        if (const int th = xml->getIntAttribute("theme", 0); th != Palette::currentTheme)
            setTheme(th);
        // Settings from before the default grew from 64 to 80 keep their percentage.
        const int lane = xml->getIntAttribute("trackHeight", 64);
        timeline.setTrackHeight(xml->hasAttribute("trackBase") ? lane : (int) std::lround(lane * 80.0 / 64.0));
        timeline.setPpb(xml->getDoubleAttribute("timelineZoom", 40.0));
        pianoRoll.setZoom(xml->getDoubleAttribute("rollZoomX", 1.0), xml->getIntAttribute("rollRowH", 0));
        stepSeq.setZoom(xml->getIntAttribute("stepCellW", 26), xml->getIntAttribute("stepRowH", 22));
        if (const int panel = xml->getIntAttribute("bottomPanel", 0); panel == 2 && !stepsOpen)
            openSteps();
        else if (panel == 1 && !pianoRollOpen)
            openPianoRoll();
        updateQuantizeButton();
        pianoRoll.setContextMode(xml->getIntAttribute("rollContext", 1));
        timeline.setScroll(xml->getDoubleAttribute("timelineScroll", 0.0), xml->getIntAttribute("timelineScrollY", 0));
        if (pianoRollOpen && xml->hasAttribute("rollScroll"))
            pianoRoll.setScroll(xml->getDoubleAttribute("rollScroll", 0.0), xml->getIntAttribute("rollTop", 66));
        if (stepsOpen && xml->hasAttribute("stepScroll"))
            stepSeq.setScroll(xml->getDoubleAttribute("stepScroll", 0.0), xml->getIntAttribute("stepScrollY", 0));
        if (xml->getBoolAttribute("mixerOpen", false) != mixerOpen)
            toggleMixer();
        if (xml->getBoolAttribute("soundPinned", false))
        {
            soundPinned = true;
            soundSide = xml->getBoolAttribute("soundRight", false);
            if (xml->getBoolAttribute("soundOpen", true))
                pinSound(true, soundSide, xml->getBoolAttribute("soundFloat", false));
        }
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
    rememberView();

    juce::XmlElement xml("Settings");
    xml.setAttribute("metronome", sequencer.isMetronomeOn());
    xml.setAttribute("countIn", countIn);
    xml.setAttribute("colourPerTrack", colourPerTrack);
    xml.setAttribute("followLine", followLine);
    xml.setAttribute("cloudAutoSave", cloudAutoSave);
    xml.setAttribute("followClip", followClip);
    xml.setAttribute("quantizeRec", quantizeRec);
    xml.setAttribute("clickStep", sequencer.getClickStep());
    xml.setAttribute("keyLock", keyLockIndex);
    xml.setAttribute("quantizeGrid", quantizeIndex);
    xml.setAttribute("pianoSnap", pianoRoll.getSnapIndex());
    xml.setAttribute("closeGap", pianoRoll.getCloseGap());
    xml.setAttribute("armedTrack", armedTrack);
    xml.setAttribute("gapAsked", pianoRoll.getAskedAboutGap());
    xml.setAttribute("mixerOpen", mixerOpen);
    xml.setAttribute("soundPinned", soundPinned);
    xml.setAttribute("soundRight", soundSide);
    xml.setAttribute("instrumentDock", instrumentDock);
    xml.setAttribute("instrumentDockBottom", instrumentDockBottom);
    xml.setAttribute("dockHeight", dockH);
    xml.setAttribute("melodiesOpen", melodiesOpen);
    xml.setAttribute("melodiesRight", melodiesRight);
    xml.setAttribute("melodiesBeats", melodyPanel.beats);
    xml.setAttribute("melodiesWidth", melodyW);
    xml.setAttribute("dockWidth", dockW);
    xml.setAttribute("sideSoundHeight", sideSoundH);
    xml.setAttribute("instrumentDockClosed", instrumentDockClosed);
    xml.setAttribute("instrumentFloat", listFloat);
    xml.setAttribute("soundFloat", soundFloat);
    xml.setAttribute("melodiesFloat", melodiesFloat);
    xml.setAttribute("instrumentWindow", floatPlace(0).toString());
    xml.setAttribute("soundWindow", floatPlace(1).toString());
    xml.setAttribute("melodiesWindow", floatPlace(2).toString());
    xml.setAttribute("soundOpen", soundOpen);
    xml.setAttribute("bottomHeight", bottomH);
    xml.setAttribute("headerWidth", timeline.getHeaderWidth());
    xml.setAttribute("clipPanelWidth", clipPanel.panelWidth);
    xml.setAttribute("theme", Palette::currentTheme);
    xml.setAttribute("uiPercent", Palette::uiPercent);
    xml.setAttribute("fontPercent", Palette::fontPercent);
    xml.setAttribute("trackHeight", timeline.trackHeight);
    xml.setAttribute("trackBase", 80);
    xml.setAttribute("timelineZoom", timeline.getPpb());
    xml.setAttribute("rollZoomX", pianoRoll.getZoomX());
    xml.setAttribute("rollRowH", pianoRoll.getRowZoom());
    xml.setAttribute("stepCellW", stepSeq.getCellW());
    xml.setAttribute("stepRowH", stepSeq.getRowH());
    xml.setAttribute("bottomPanel", stepsOpen ? 2 : pianoRollOpen ? 1 : 0);
    xml.setAttribute("rollContext", pianoRoll.getContextMode());
    xml.setAttribute("timelineScroll", timeline.getViewStart());
    xml.setAttribute("timelineScrollY", timeline.getScrollY());
    xml.setAttribute("rollScroll", pianoRoll.getViewStart());
    xml.setAttribute("rollTop", pianoRoll.getTopPitch());
    xml.setAttribute("stepScroll", stepSeq.getScrollStep());
    xml.setAttribute("stepScrollY", stepSeq.getScrollRow());
    const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/settings.xml");
    file.getParentDirectory().createDirectory();
    xml.writeTo(file);
}

void MainComponent::newProject()
{
    addProject(Song(), juce::File(), false, true);   // always a new tab
}

// Closing the app asks about every project with unsaved changes, one after the other.
void MainComponent::requestQuit()
{
    quitStep(0);
}

void MainComponent::quitStep(int from)
{
    if (*autoSaveRunning)   // quitting would cut the upload off
    {
        afterAutoSave([this, from] { quitStep(from); });
        return;
    }
    bool anythingToAsk = dirty;
    for (int k = 0; k < (int) projects.size(); ++k)
        anythingToAsk = anythingToAsk || (k != activeProject && projects[(size_t) k].dirty);
    if (! anythingToAsk && onClosing)
        onClosing();   // at once: storing the project already takes a moment with plugins
    storeActiveProject();
    for (int k = from; k < (int) projects.size(); ++k)
        if (projects[(size_t) k].dirty)
        {
            if (k != activeProject)
                switchProject(k);
            confirmDiscard([this, k]
            {
                if (currentFile == juce::File() && dirty)   // discarded and only in the cloud: don't bring the changes back from the local copy
                    cloudLink = projects[(size_t) k].cloud = {};
                dirty = false;
                projects[(size_t) k].dirty = false;
                cloudSync.behind = projects[(size_t) k].sync.behind = false;   // what was discarded is not auto-saved
                quitStep(k + 1);
            });
            return;
        }
    if (onClosing)
        onClosing();   // (after a question about unsaved changes)
    saveSession(true);   // everything is saved or discarded by now: the open projects are remembered, the backups go
    juce::JUCEApplication::quit();
}

// The open projects are written to session.json (with a backup of the unsaved changes of each), so after a restart - or a crash -
// all the tabs come back, every backup belonging to its own project file.
void MainComponent::saveSession(bool force)
{
    juce::Array<juce::var> list;
    juce::String sig = juce::String(activeProject) + ";";
    for (int i = 0; i < (int) projects.size(); ++i)
    {
        const bool live = i == activeProject;
        const auto& file = live ? currentFile : projects[(size_t) i].file;
        const bool isDirty = live ? dirty : projects[(size_t) i].dirty;
        sig += file.getFullPathName() + (isDirty ? "*" : "") + ";";
        auto* entry = new juce::DynamicObject();
        entry->setProperty("file", file.getFullPathName());
        entry->setProperty("unsaved", isDirty);
        entry->setProperty("name", live ? projectName : projects[(size_t) i].name);
        entry->setProperty("view", live && ! switchingProject ? captureView() : projects[(size_t) i].view);   // (mid-switch the screen is not its view yet)
        const auto& link = live ? cloudLink : projects[(size_t) i].cloud;
        if (link.id.isNotEmpty())
        {
            entry->setProperty("cloudId", link.id);
            entry->setProperty("cloudRev", link.rev);
            entry->setProperty("cloudUser", link.user);
            entry->setProperty("cloudServer", link.server);
            entry->setProperty("cloudOld", link.old);
            sig += link.id + ":" + juce::String(link.rev) + ":" + (live ? projectName : projects[(size_t) i].name) + ";";
        }
        list.add(juce::var(entry));
    }
    // The list is rewritten whenever it changes (tabs, files, unsaved marks); the backups of unsaved changes also on `force` (every 30 s).
    if (!force && sig == lastSessionSig)
        return;
    lastSessionSig = sig;
    // Here only copies are taken; `backupWriter` (one job after the other) turns them into text and writes the files.
    std::vector<std::pair<int, Song>> backups;
    std::vector<int> obsolete;
    for (int i = 0; i < (int) projects.size(); ++i)
    {
        const bool live = i == activeProject;
        const bool isDirty = live ? dirty : projects[(size_t) i].dirty;
        const bool cloudOnly = (live ? currentFile : projects[(size_t) i].file) == juce::File()
                               && (live ? cloudLink : projects[(size_t) i].cloud).id.isNotEmpty();   // no file to come back from
        if (!isDirty && !cloudOnly)
        {
            obsolete.push_back(i);
            continue;
        }
        if (live)
            captureVstStates();
        backups.emplace_back(i, live ? song : projects[(size_t) i].song);
    }
    for (int i = (int) projects.size(); i < 64; ++i)
        obsolete.push_back(i);
    auto* root = new juce::DynamicObject();
    root->setProperty("active", activeProject);
    root->setProperty("projects", list);
    backupWriter.addJob([backups = std::move(backups), obsolete = std::move(obsolete), text = juce::JSON::toString(juce::var(root))]
    {
        dataDir().createDirectory();
        for (const auto& b : backups)
            projectBackup(b.first).replaceWithText(ProjectFile::toJson(b.second));
        for (const int i : obsolete)
            projectBackup(i).deleteFile();
        sessionFile().replaceWithText(text);
    });
}

// On launch: bring back the open projects (unsaved changes from their backups). Without a session file: the last project.
void MainComponent::restoreLastSession()
{
    std::vector<OpenProject> restored;
    int active = 0, activeRestored = -1;
    if (const auto root = juce::JSON::parse(sessionFile()); root.isObject())
    {
        active = (int) root.getProperty("active", 0);
        if (auto* list = root.getProperty("projects", {}).getArray())
            for (int i = 0; i < list->size(); ++i)
            {
                const auto& entry = (*list)[i];
                const juce::File file(entry.getProperty("file", "").toString());
                const bool unsaved = (bool) entry.getProperty("unsaved", false);
                OpenProject p;
                if (unsaved && projectBackup(i).existsAsFile() && ProjectFile::fromJson(projectBackup(i).loadFileAsString(), p.song))
                    p.dirty = true;                 // the unsaved changes come back, still marked as unsaved
                else if (file.getFullPathName().isNotEmpty() && file.existsAsFile() && ProjectFile::fromJson(file.loadFileAsString(), p.song))
                    p.dirty = false;
                else if (entry.hasProperty("cloudId") && projectBackup(i).existsAsFile() && ProjectFile::fromJson(projectBackup(i).loadFileAsString(), p.song))
                    p.dirty = false;                // only in the cloud: the copy kept here
                else
                    continue;                       // gone and nothing to restore
                p.name = entry.getProperty("name", "").toString();
                p.view = entry.getProperty("view", {});
                p.cloud = { entry.getProperty("cloudId", "").toString(), (int) entry.getProperty("cloudRev", 0), entry.getProperty("cloudUser", "").toString(),
                            entry.getProperty("cloudServer", cloudLegacyServer()).toString(), (bool) entry.getProperty("cloudOld", false) };
                p.file = file;
                p.committed = p.song;
                restored.push_back(std::move(p));
                if (i == active)
                    activeRestored = (int) restored.size() - 1;   // (the position among the tabs that came back)
            }
        if (activeRestored >= 0)
            active = activeRestored;
        else
            active = (int) restored.size() - 1;   // the tab that was open is gone: the last one
    }
    if (!restored.empty())
    {
        projects = std::move(restored);
        loadProjectState(juce::jlimit(0, (int) projects.size() - 1, active));
        return;
    }

    // No session (an older version ran last): the last project, or the old single backup as a project of its own.
    const juce::File last(lastProjectFile().loadFileAsString().trim());
    if (last.getFullPathName().isNotEmpty() && last.existsAsFile() && readProject(last))
    {
        currentFile = last;
        cloudLink = cloudLinkOf(last);
        dirty = false;
    }
    if (autosaveFile().existsAsFile() && readProject(autosaveFile()))
    {
        currentFile = juce::File();   // never attached to the last project's file: it may be something else
        cloudLink = {};
        dirty = true;
    }
}
