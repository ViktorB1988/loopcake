// Open / save / new project, autosave, restoring the last session, app settings
#include "MainComponent.h"
#include "MainCommon.h"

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
