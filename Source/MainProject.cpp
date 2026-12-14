// Open / save / new project, autosave, restoring the last session, app settings
#include "MainComponent.h"
#include "MainCommon.h"
#include "../engine/SongEdit.h"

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

    // A different project: nothing of the old one stays selected or open.
    if (pianoRollOpen)
        closePianoRoll();
    if (stepsOpen)
        closeSteps();
    timeline.selectedClip = -1;
    timeline.extraSel.clear();
    timeline.selectedClipTrack = 0;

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

// ---- Several open projects (tabs) -----------------------------------------------------------------------------

void MainComponent::storeActiveProject()
{
    captureVstStates();
    auto& p = projects[(size_t) activeProject];
    p.song = song;
    p.committed = committed;
    p.undo = undoStack;
    p.redo = redoStack;
    p.file = currentFile;
    p.dirty = dirty;
    p.position = sequencer.getPositionBeats();
}

void MainComponent::loadProjectState(int index)
{
    const OpenProject p = projects[(size_t) index];
    activeProject = index;
    applyProject(p.song);
    undoStack = p.undo;
    redoStack = p.redo;
    committed = p.committed;
    currentFile = p.file;
    dirty = p.dirty;
    if (p.position > 0.0)
        sequencer.setPositionBeats(p.position);
    autosaveFile().deleteFile();   // the backup belonged to the project that was on screen before
    refreshProjectTabs();
}

void MainComponent::switchProject(int index)
{
    if (index < 0 || index >= (int) projects.size() || index == activeProject)
        return;
    storeActiveProject();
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
    if (forceNewTab || !replaceableTab())
    {
        storeActiveProject();
        projects.emplace_back();
        activeProject = (int) projects.size() - 1;
    }
    applyProject(std::move(s));
    currentFile = f;
    dirty = isDirty;
    autosaveFile().deleteFile();
    refreshProjectTabs();
}

void MainComponent::closeProject(int index)
{
    if (index < 0 || index >= (int) projects.size())
        return;
    if (index != activeProject)
        switchProject(index);   // what is closed is shown first (and can be saved)
    confirmDiscard([this, index]
    {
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
    refreshProjectTabs();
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
        if (file == juce::File())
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
    for (int x : { sequencer.isMetronomeOn() ? 1 : 0, countIn ? 1 : 0, quantizeRec ? 1 : 0, quantizeIndex, mixerOpen ? 1 : 0, pianoRoll.getSnapIndex(), pianoRoll.getCloseGap() ? 1 : 0, pianoRoll.getAskedAboutGap() ? 1 : 0, armedTrack, bottomH, (int) (sequencer.getClickStep() * 100), keyLockIndex, Palette::currentTheme, Palette::uiPercent, Palette::fontPercent, timeline.trackHeight })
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
        if (const int th = xml->getIntAttribute("theme", 0); th != Palette::currentTheme)
            setTheme(th);
        timeline.setTrackHeight(xml->getIntAttribute("trackHeight", 64));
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
    xml.setAttribute("theme", Palette::currentTheme);
    xml.setAttribute("uiPercent", Palette::uiPercent);
    xml.setAttribute("fontPercent", Palette::fontPercent);
    xml.setAttribute("trackHeight", timeline.trackHeight);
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
    storeActiveProject();
    for (int k = from; k < (int) projects.size(); ++k)
        if (projects[(size_t) k].dirty)
        {
            if (k != activeProject)
                switchProject(k);
            confirmDiscard([this, k]
            {
                dirty = false;
                projects[(size_t) k].dirty = false;
                quitStep(k + 1);
            });
            return;
        }
    autosaveFile().deleteFile();
    juce::JUCEApplication::quit();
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
