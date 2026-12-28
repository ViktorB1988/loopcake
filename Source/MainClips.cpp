// Clip editing commands: move, trim, loop, copy / cut / paste, duplicate, split, delete (the song logic lives in SongEdit.h)
#include "MainComponent.h"
#include "MainCommon.h"
#include "../engine/SongEdit.h"

void MainComponent::deleteSelectedClip()
{
    const auto sel = timeline.allSelected();
    if (tracksLocked() || sel.empty())
        return;
    if (pianoRollOpen)
    {
        // The roll shows a clip that is about to go away (only when something is really deleted).
        for (const auto& p : sel)
            if (SongEdit::validClip(song, p.first, p.second)) { closePianoRoll(); break; }
    }
    const bool any = SongEdit::deleteClips(song, sel);
    timeline.selectedClip = -1;
    timeline.extraSel.clear();
    if (any)
        publishSong();
}

void MainComponent::combineSelectedClips()
{
    const auto sel = timeline.allSelected();
    if (tracksLocked() || !SongEdit::canCombine(song, sel))
        return;
    const auto r = SongEdit::combineClips(song, sel);
    if (!r)
        return;
    timeline.extraSel.clear();
    timeline.selectedClipTrack = r.track;
    timeline.selectedClip = r.clip;
    publishSong();
    if (pianoRollOpen)
        pianoRoll.setClip(r.track, r.clip);
}

// Right-click on highlighted clips > Create Section: a named border around them (only when no clip in that area is left out).
void MainComponent::createSectionFromSelection()
{
    const int index = tracksLocked() ? -1 : SongEdit::createSection(song, timeline.allSelected());
    if (index < 0)
        return;
    publishSong();
    timeline.repaint();
    renameSection(index);   // ask for a name right away (the suggested letter can simply be kept)
}

void MainComponent::renameSection(int index)
{
    if (index < 0 || index >= (int) song.sections.size())
        return;
    auto* w = new juce::AlertWindow("Rename section", "Name of the section:", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor("name", song.sections[(size_t) index].name);
    w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    FlatLook::compactAlert(*w, "Name of the section:");
    w->enterModalState(true, juce::ModalCallbackFunction::create([this, w, index](int r)
    {
        const auto name = w->getTextEditorContents("name").trim().substring(0, 12);
        if (r == 1 && name.isNotEmpty() && index < (int) song.sections.size())
        {
            song.sections[(size_t) index].name = name.toStdString();
            publishSong();
            timeline.repaint();
        }
    }), true);
}

void MainComponent::toggleMuteSelectedClips()
{
    const auto sel = timeline.allSelected();
    if (tracksLocked() || sel.empty())
        return;
    bool allMuted = true;
    for (const auto& [t, i] : sel)
        if (SongEdit::validClip(song, t, i) && !song.tracks[(size_t) t].clips[(size_t) i].muted)
            allMuted = false;
    for (const auto& [t, i] : sel)
        if (SongEdit::validClip(song, t, i))
            song.tracks[(size_t) t].clips[(size_t) i].muted = !allMuted;
    publishSong();
    timeline.repaint();
}

void MainComponent::showClipMenu()
{
    const auto sel = timeline.allSelected();
    if (sel.empty())
        return;
    juce::PopupMenu m;
    {
        Section area;
        m.addItem(195, "Create Section", SongEdit::sectionArea(song, sel, area) && (int) song.sections.size() < maxSections);
    }
    m.addItem(191, "Combine into one clip", SongEdit::canCombine(song, sel));
    m.addSeparator();
    m.addItem(12, "Edit notes");
    m.addItem(2, "Rename...");
    {
        bool allMuted = true;
        for (const auto& [t, i] : sel)
            if (SongEdit::validClip(song, t, i) && !song.tracks[(size_t) t].clips[(size_t) i].muted)
                allMuted = false;
        m.addItem(193, allMuted ? "Unmute" : "Mute", true, allMuted);
        m.addItem(198, "Override sound settings...", true, clipPanelOpen);
    }
    m.addItem(901, "Add to Melodies for inspiration");
    if (SongEdit::validClip(song, timeline.selectedClipTrack, timeline.selectedClip)
        && song.tracks[(size_t) timeline.selectedClipTrack].instrument == Instrument::drums)
    {
        m.addItem(904, "Edit in Beat builder", sel.size() == 1);
        m.addItem(905, "Add to Beats for inspiration");
    }
    m.addSeparator();
    m.addItem(13, "Duplicate");
    m.addItem(14, "Split at playhead");
    m.addItem(19, "Loop clip", true, sel.size() == 1 && SongEdit::validClip(song, sel[0].first, sel[0].second) && song.tracks[(size_t) sel[0].first].clips[(size_t) sel[0].second].patternLength > 0.0);
    {
        // Octave shifts of the highlighted clips; only offered when every note still fits into the MIDI range.
        int lo = 127, hi = 0;
        bool melodic = false;
        for (const auto& [t, i] : sel)
            if (SongEdit::validClip(song, t, i) && song.tracks[(size_t) t].instrument != Instrument::drums)
            {
                melodic = true;
                for (const auto& n : song.tracks[(size_t) t].clips[(size_t) i].notes) { lo = juce::jmin(lo, n.pitch); hi = juce::jmax(hi, n.pitch); }
            }
        juce::PopupMenu oct;
        for (int o : { 2, 1, -1, -2 })
            oct.addItem(1000 + o + 2, juce::String(o > 0 ? "Up " : "Down ") + juce::String(std::abs(o)) + (std::abs(o) == 1 ? " octave" : " octaves"),
                        melodic && hi >= lo && lo + o * 12 >= 0 && hi + o * 12 <= 127);
        m.addSubMenu("Transpose octave", oct, melodic && hi >= lo);
    }
    {
        juce::PopupMenu st;
        st.addItem(1100, "Stretch x2 (notes twice as long, plays slower)");
        st.addItem(1101, "Stretch x1.5");
        st.addItem(1102, "Shrink x0.75");
        st.addItem(1103, "Shrink x0.5 (notes half as long, plays faster)");
        m.addSubMenu("Stretch / shrink clip", st);
    }
    m.addSeparator();
    m.addItem(17, "Copy");
    m.addItem(16, "Cut");
    m.addItem(18, "Paste at position line", haveClipboardClip);
    m.addSeparator();
    m.addItem(190, "Keep only this take (delete the other takes)", hasOtherTakes());
    m.addItem(15, "Delete");
    const int clickedTrack = timeline.selectedClipTrack, clickedClip = timeline.selectedClip;
    m.showMenuAsync(juce::PopupMenu::Options(), [this, sel, clickedTrack, clickedClip](int id)
    {
        if (id == 2)
        {
            if (SongEdit::validClip(song, clickedTrack, clickedClip))
                timeline.startRenameClip(clickedTrack, clickedClip);
        }
        else if (id >= 1100)
        {
            static const double factors[] = { 2.0, 1.5, 0.75, 0.5 };
            stretchSelectedClips(factors[juce::jlimit(0, 3, id - 1100)]);
        }
        else if (id >= 1000)
        {
            if (tracksLocked())
                return;
            const int semis = (id - 1002) * 12;
            for (const auto& [t, i] : sel)
                if (SongEdit::validClip(song, t, i) && song.tracks[(size_t) t].instrument != Instrument::drums)
                    for (auto& n : song.tracks[(size_t) t].clips[(size_t) i].notes)
                        n.pitch = juce::jlimit(0, 127, n.pitch + semis);
            publishSong();
            if (pianoRollOpen)
                pianoRoll.reload();
            timeline.repaint();
        }
        else if (id != 0)
            appMenu.menuItemSelected(id, 0);
    });
}

// Right-click on an empty spot of a lane.
void MainComponent::showLaneMenu(int t, int lane, double beat)
{
    juce::PopupMenu m;
    m.addItem(1, "New clip here");
    m.addItem(2, "Paste here", haveClipboardClip);
    m.addItem(3, "Select all from the position line onward");
    m.showMenuAsync(juce::PopupMenu::Options(), [this, t, lane, beat](int id)
    {
        if (id == 1 && !tracksLocked() && t >= 0 && t < (int) song.tracks.size())
        {
            auto& clips = song.tracks[(size_t) t].clips;
            Clip c;
            c.length = song.barBeats();
            c.lane = lane;
            c.start = freeClipStart(clips, std::floor(beat / song.barBeats()) * song.barBeats(), c.length, -1, true, lane);
            clips.push_back(c);
            publishSong();
            timeline.highlight({ { t, (int) clips.size() - 1 } });
        }
        else if (id == 2)
            pasteClipAt(t, lane, std::round(beat / timeline.grid()) * timeline.grid());
        else if (id == 3)
            timeline.highlightFrom(sequencer.getPositionBeats());
    });
}

// Every highlighted clip: notes (starts and lengths) and the clip itself are scaled; the clip length stays a whole number of bars.
void MainComponent::stretchSelectedClips(double factor)
{
    if (tracksLocked())
        return;
    bool any = false, blocked = false;
    for (const auto& [t, i] : timeline.allSelected())
    {
        if (!SongEdit::validClip(song, t, i))
            continue;
        if (SongEdit::stretchClip(song, t, i, factor))
            any = true;
        else
            blocked = true;   // the next clip is in the way
    }
    if (any)
    {
        publishSong();
        if (pianoRollOpen)
            pianoRoll.reload();
        timeline.repaint();
    }
    if (blocked)
        {
        statusMessage = "Some clips were not changed: the next clip is in the way.";
        statusMessageUntilMs = juce::Time::getMillisecondCounter() + 5000;
        repaint();
    }
}

void MainComponent::refreshRollIfShowing(int t, int clip)
{
    if (pianoRollOpen && pianoRoll.getTrack() == t && pianoRoll.getClip() == clip)
        pianoRoll.reload();
}

void MainComponent::moveClip(int from, int clip, int to, double newStart, int lane)
{
    if (tracksLocked())
        return;
    const auto r = SongEdit::moveClip(song, from, clip, to, newStart, lane);
    if (!r)
        return;
    timeline.extraSel.clear();   // clip numbers shift
    timeline.selectedClipTrack = r.track;
    timeline.selectedClip = r.clip;
    if (pianoRollOpen)
        pianoRoll.setClip(r.track, r.clip);
    publishSong();
    setArmedTrack(r.track);
}

void MainComponent::trimClip(int t, int i, double newStart, double newEnd)
{
    if (tracksLocked() || !SongEdit::trimClip(song, t, i, newStart, newEnd))
        return;
    refreshRollIfShowing(t, i);
    publishSong();
}

void MainComponent::toggleLoopSelectedClip()
{
    const int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (tracksLocked() || !SongEdit::toggleLoop(song, t, i))
        return;
    refreshRollIfShowing(t, i);
    publishSong();
}

void MainComponent::sayStatus(const juce::String& text)
{
    statusMessage = text;
    statusMessageUntilMs = juce::Time::getMillisecondCounter() + 4000;
    repaint();
}

void MainComponent::showPasted(const std::vector<std::pair<int, int>>& placed)
{
    if (placed.empty())
        return sayStatus("Nothing could be pasted");
    const auto& first = song.tracks[(size_t) placed.front().first].clips[(size_t) placed.front().second];
    timeline.ensureTrackVisible(placed.front().first);
    timeline.showBeat(first.start);
    sayStatus((placed.size() == 1 ? juce::String("Clip") : juce::String((int) placed.size()) + " clips") + " pasted at bar "
              + juce::String((int) std::floor(first.start / song.barBeats() + 1.0e-9) + 1));
}

void MainComponent::copySelectedClip()
{
    const int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (!SongEdit::validClip(song, t, i))
        return sayStatus("Highlight a clip to copy it");
    clipboardClip = song.tracks[(size_t) t].clips[(size_t) i];
    clipboardTrack = t;
    clipboardGroup.clear();
    if (const auto sel = timeline.allSelected(); sel.size() > 1)   // several highlighted clips are copied together
        for (const auto& p : sel)
            if (SongEdit::validClip(song, p.first, p.second))
                clipboardGroup.emplace_back(p.first, song.tracks[(size_t) p.first].clips[(size_t) p.second]);
    haveClipboardClip = true;
    captureVstStates();   // so a plugin's preset travels along into another project
    clipboardProjectKey = activeProjectKey();
    clipboardSources = song.tracks;
    for (auto& source : clipboardSources)
        source.clips.clear();
    sayStatus(clipboardGroup.size() > 1 ? juce::String((int) clipboardGroup.size()) + " clips copied" : juce::String("Clip copied"));
}

void MainComponent::cutSelectedClip()
{
    copySelectedClip();
    if (haveClipboardClip)
        deleteSelectedClip();
}

void MainComponent::pasteClip()
{
    if (tracksLocked())
        return sayStatus("Can't paste while recording or exporting");
    if (!haveClipboardClip)
        return sayStatus("Nothing copied yet");
    // While the position bar is held, the clips land where it is (the topmost one on the highlighted track).
    const double held = timeline.heldHeadBeat();
    if (held >= 0.0 && clipboardProjectKey == activeProjectKey())
    {
        int from = clipboardTrack, lane = clipboardClip.lane;
        if (clipboardGroup.size() > 1)
        {
            from = clipboardGroup.front().first;
            for (const auto& g : clipboardGroup)
                from = juce::jmin(from, g.first);
        }
        const int target = trackActive && SongEdit::validTrack(song, armedTrack) ? armedTrack
                         : SongEdit::validTrack(song, from) ? from : armedTrack;
        pasteClipAt(target, target == from ? lane : 0, held, true);
        return;
    }
    // One clip copied and a different one highlighted: ask where it goes.
    if (const int t = timeline.selectedClipTrack, i = timeline.selectedClip;
        clipboardGroup.size() <= 1 && SongEdit::validClip(song, t, i)
        && !SongEdit::sameNotes(clipboardClip, song.tracks[(size_t) t].clips[(size_t) i]))
    {
        juce::Component::SafePointer<MainComponent> safe(this);
        juce::AlertWindow::showYesNoCancelBox(juce::MessageBoxIconType::QuestionIcon, "Paste",
            "Paste the copied notes into the highlighted clip, or paste the copied clip after it?",
            "Into the clip", "After the clip", "Cancel", this,
            juce::ModalCallbackFunction::create([safe, t, i](int result)
            {
                if (safe != nullptr && (result == 1 || result == 2))
                    safe->pasteAtClip(t, i, result == 1);
            }));
        return;
    }
    if (clipboardProjectKey != activeProjectKey())   // copied in another project: same place, on the highlighted track
    {
        auto group = clipboardGroup;
        if (group.size() <= 1)
            group = { { clipboardTrack, clipboardClip } };
        if (held >= 0.0 && !group.empty())
        {
            double lo = group.front().second.start;
            for (const auto& g : group)
                lo = juce::jmin(lo, g.second.start);
            for (auto& g : group)
                g.second.start += held - lo;
            int top = maxTracks;
            for (const auto& g : group)
                top = juce::jmin(top, g.first);
            auto incoming = group;
            for (auto& g : incoming)
                g.first += trackActive && SongEdit::validTrack(song, armedTrack) ? armedTrack - top : 0;
            SongEdit::makeRoom(song, incoming);
        }
        const auto placed = SongEdit::pasteFromProject(song, group, clipboardSources, trackActive ? armedTrack : -1);
        if (placed.empty())
            return sayStatus("Nothing could be pasted");
        publishSong();
        syncEngines();   // (added tracks need their instruments)
        timeline.selectedClipTrack = placed.front().first;
        timeline.selectedClip = placed.front().second;
        timeline.extraSel.assign(placed.begin() + 1, placed.end());
        showPasted(placed);
        return;
    }
    if (clipboardGroup.size() > 1)
    {
        // Several clips: they keep their distances, tracks and lanes; they land at the position line, or right behind clips in the way.
        double groupEnd = 0.0;
        for (const auto& g : clipboardGroup)
            groupEnd = juce::jmax(groupEnd, g.second.start + g.second.length);
        const auto placed = SongEdit::pasteClips(song, clipboardGroup, groupEnd);   // right behind the copied clips
        if (placed.empty())
            return;
        publishSong();   // (lane tidying keeps the clip numbers)
        timeline.selectedClipTrack = placed.front().first;
        timeline.selectedClip = placed.front().second;
        timeline.extraSel.assign(placed.begin() + 1, placed.end());
        showPasted(placed);
        return;
    }
    // Right behind the copied clip, on its own track and lane (whichever track is highlighted).
    const int target = SongEdit::validTrack(song, clipboardTrack) ? clipboardTrack : armedTrack;
    const auto r = SongEdit::pasteClip(song, clipboardClip, target, clipboardClip.start + clipboardClip.length,
                                     target == clipboardTrack ? clipboardClip.lane : 0);
    if (!r)
        return;
    timeline.selectedClipTrack = r.track;
    timeline.selectedClip = r.clip;
    publishSong();
    showPasted({ { r.track, r.clip } });
}

// The answer to the question of pasteClip.
void MainComponent::pasteAtClip(int t, int i, bool into)
{
    if (tracksLocked() || !haveClipboardClip || !SongEdit::validClip(song, t, i))
        return;
    const Clip marked = song.tracks[(size_t) t].clips[(size_t) i];
    if (into)
    {
        const bool all = SongEdit::pasteNotesInto(song, clipboardClip, t, i);
        refreshRollIfShowing(t, i);
        publishSong();
        timeline.repaint();
        sayStatus(all ? "Notes pasted into the clip" : "Notes pasted into the clip; those past its end are silent (no room to make it longer)");
        return;
    }
    const auto r = SongEdit::pasteClip(song, clipboardClip, t, marked.start + marked.length, marked.lane);
    if (!r)
        return;
    timeline.selectedClipTrack = r.track;
    timeline.selectedClip = r.clip;
    timeline.extraSel.clear();
    publishSong();
    showPasted({ { r.track, r.clip } });
}

// Several clips keep their distances, tracks and lanes relative to the first; a single one goes onto the clicked lane.
// A clip that would run into another one moves on to just behind it.
void MainComponent::pasteClipAt(int track, int lane, double beat, bool moveOthers)
{
    if (tracksLocked() || !haveClipboardClip || !SongEdit::validTrack(song, track))
        return;
    std::vector<std::pair<int, Clip>> group = clipboardGroup;
    if (group.size() <= 1)
        group = { { 0, clipboardClip } };
    int first = group.front().first;
    double lo = group.front().second.start;
    for (const auto& [t, clip] : group)
    {
        first = juce::jmin(first, t);
        lo = juce::jmin(lo, clip.start);
    }
    if (moveOthers)   // the clips that are there give way, instead of the pasted ones
    {
        auto incoming = group;
        for (auto& [t, clip] : incoming)
        {
            t = juce::jmin((int) song.tracks.size() - 1, track + t - first);
            clip.start = beat + clip.start - lo;
            if (group.size() <= 1)
                clip.lane = lane;
        }
        SongEdit::makeRoom(song, incoming);
    }
    std::vector<std::pair<int, int>> placed;
    for (const auto& [t, clip] : group)
    {
        const int target = juce::jmin((int) song.tracks.size() - 1, track + t - first);
        if (const auto r = SongEdit::pasteClip(song, clip, target, beat + clip.start - lo, group.size() > 1 ? clip.lane : lane))
            placed.emplace_back(r.track, r.clip);
    }
    if (placed.empty())
        return;
    publishSong();
    timeline.selectedClipTrack = placed.front().first;
    timeline.selectedClip = placed.front().second;
    timeline.extraSel.assign(placed.begin() + 1, placed.end());
    timeline.repaint();
}

void MainComponent::duplicateSelectedClip()
{
    if (tracksLocked())
        return;
    const auto r = SongEdit::duplicateClip(song, timeline.selectedClipTrack, timeline.selectedClip);
    if (!r)
        return;
    timeline.selectedClip = r.clip;
    if (pianoRollOpen)
        pianoRoll.setClip(r.track, r.clip);
    publishSong();
}

// Splits the selected clip at the playhead (rounded to a quarter beat). Notes that cross the cut
// are cut in two.
void MainComponent::splitSelectedClip()
{
    int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (tracksLocked() || !SongEdit::validTrack(song, t))
        return;
    const double head = sequencer.getPositionBeats();
    if (!SongEdit::validClip(song, t, i))
    {
        // Nothing highlighted: split the clip of the active track that is under the position line.
        t = armedTrack;
        i = SongEdit::clipAt(song, t, head);
        if (i < 0)
            return;
        timeline.selectedClipTrack = t;
    }
    const auto r = SongEdit::splitClip(song, t, i, head);
    if (!r)
        return;
    timeline.extraSel.clear();
    timeline.selectedClip = -1;   // after a split nothing is highlighted
    timeline.selectedClipTrack = r.track;
    if (pianoRollOpen)
        pianoRoll.setClip(r.track, r.clip);   // the roll keeps showing the first half (clip numbers shift)
    publishSong();
}

// ---- Loop and takes -------------------------------------------------------------------------------------------

// What the Loop button repeats: a section whose clips are highlighted (from its start to its end), else the highlighted clips, else the whole song (rounded up to whole bars; an empty song: 4 bars).
bool MainComponent::loopRange(double& lo, double& hi) const
{
    const double bar = song.barBeats();
    if (noteLoop && noteRange(lo, hi))
        return true;
    if (markFrom >= 0.0 && markTo > markFrom)   // a range set in the beat-number menu comes before the highlighted clips
    {
        lo = markFrom;
        hi = markTo;
        return true;
    }
    if (loopTag != 0 && lastSolo.empty())
        return false;
    if (const int k = loopTag != 0 ? -1 : SongEdit::sectionOfClips(song, lastSolo); k >= 0)
    {
        lo = song.sections[(size_t) k].start;
        hi = song.sections[(size_t) k].end;
        return hi > lo + 0.25;
    }
    if (!lastSolo.empty())
    {
        lo = 1.0e18;
        hi = -1.0;
        for (const auto& p : lastSolo)
        {
            if (!SongEdit::validClip(song, p.first, p.second))
                continue;
            const auto& c = song.tracks[(size_t) p.first].clips[(size_t) p.second];
            lo = juce::jmin(lo, c.start);
            hi = juce::jmax(hi, c.start + c.length);
        }
        return hi > lo + 0.25;
    }
    double end = playbackEnd();
    if (end <= 0.0)
        end = 4.0 * bar;
    lo = 0.0;
    hi = std::ceil(end / bar - 1.0e-9) * bar;
    return hi > lo + 0.25;
}

int MainComponent::loopedTrack() const
{
    if (loopTag != 0)
        for (int t = 0; t < (int) song.tracks.size(); ++t)
            if (song.tracks[(size_t) t].loopTag == loopTag)
                return t;
    return -1;
}

// The track the Loop button means as a whole; -1: none, it goes by the highlighted clips.
int MainComponent::trackForLoop() const
{
    if (sequencer.isRecording())
        return -1;
    auto sel = timeline.allSelected();
    std::sort(sel.begin(), sel.end());
    if (trackActive && armedTrack >= 0 && armedTrack < (int) song.tracks.size() && (timeline.headerPicked || sel.empty())
        && ! song.tracks[(size_t) armedTrack].clips.empty())
        return armedTrack;
    if (sel.size() >= 2 && sel == SongEdit::clipsOfLane(song, sel.front().first, -1))
        return sel.front().first;
    return -1;
}

int MainComponent::laneForLoop(int t) const
{
    const bool picked = trackActive && t == armedTrack && (timeline.headerPicked || timeline.allSelected().empty());
    return picked && timeline.pickedLane >= 1 && ! SongEdit::clipsOfLane(song, t, timeline.pickedLane).empty() ? timeline.pickedLane : -1;
}

// The Loop button is lit when what is selected has the LOOP flag (or when the loop is not taken from clips at all).
bool MainComponent::loopButtonLit() const
{
    if (! loopEnabled || noteLoop || timeline.loopClips.empty())
        return loopEnabled;
    auto sel = timeline.allSelected();
    sel.erase(std::remove_if(sel.begin(), sel.end(), [this](const std::pair<int, int>& p) { return ! SongEdit::validClip(song, p.first, p.second); }), sel.end());
    if (trackActive && armedTrack >= 0 && armedTrack < (int) song.tracks.size() && (timeline.headerPicked || sel.empty()))
        return loopedTrack() == armedTrack && (loopTagLane < 0 || loopTagLane == timeline.pickedLane);
    auto looped = lastSolo;
    std::sort(looped.begin(), looped.end());
    std::sort(sel.begin(), sel.end());
    return std::includes(looped.begin(), looped.end(), sel.begin(), sel.end());
}

// "Loop track" / "Loop lane" in a track header's menu, and the LOOP chip there.
void MainComponent::toggleLoopScope(int t, int lane)
{
    if (sequencer.isRecording() || t < 0 || t >= (int) song.tracks.size())
        return;
    if (loopEnabled && loopedTrack() == t && loopTagLane == lane)
    {
        loopEnabled = false;
        loopButton.setToggleState(false, juce::dontSendNotification);
        updateLoop();
        return;
    }
    const auto clips = SongEdit::clipsOfLane(song, t, lane);
    if (clips.empty())
        return;
    stopNoteLoop();
    timeline.headerPicked = false;   // (the Loop button now switches this off again)
    markFrom = markTo = -1.0;   // replaces a range set by hand
    loopTag = ++lastLoopTag;
    loopTagLane = lane;
    const auto name = song.tracks[(size_t) t].name;
    auto mark = [this, t, &name](Song& s)   // (also the undo states, so an undo keeps the loop)
    {
        if (t < (int) s.tracks.size() && s.tracks[(size_t) t].name == name)
            s.tracks[(size_t) t].loopTag = loopTag;
    };
    mark(song);
    mark(committed);
    for (auto* stack : { &undoStack, &redoStack })
        for (auto& s : *stack)
            mark(s);
    loopEnabled = true;
    loopButton.setToggleState(true, juce::dontSendNotification);
    timeline.highlight(clips);
    lastSolo = clips;
    updateLoop();
    double lo = 0.0, hi = 0.0;
    if (! sequencer.isPlaying() && loopRange(lo, hi))
        seek(lo);
}

// Keeps lastSolo on the same clips while Loop is on, whatever happens to their numbers.
void MainComponent::followLoopClips()
{
    if (loopTag != 0)
    {
        if (const int t = loopedTrack(); loopEnabled && t >= 0)
        {
            lastSolo = SongEdit::clipsOfLane(song, t, loopTagLane);   // whatever it holds now
            loopMarks.clear();
            loopMarked.clear();
            loopMarkProject = activeProjectKey();
            return;
        }
        loopTag = 0;
        if (loopEnabled && loopMarkProject == activeProjectKey())   // the looped track is gone
        {
            loopEnabled = false;
            loopButton.setToggleState(false, juce::dontSendNotification);
            lastSolo.clear();
        }
    }
    if (! loopEnabled || loopMarkProject != activeProjectKey())
    {
        if (loopEnabled && loopMarkProject >= 0)
            lastSolo = timeline.allSelected();   // (another project: its own clips)
        loopMarks.clear();
        loopMarked.clear();
        loopMarkProject = loopEnabled ? activeProjectKey() : -1;
        if (! loopEnabled)
            return;
    }
    if (lastSolo != loopMarked)   // switched on just now, or "Loop section" chose other clips
    {
        loopMarks.clear();
        for (const auto& [t, i] : lastSolo)
            if (SongEdit::validClip(song, t, i))
                loopMarks.push_back({ t, i, song.tracks[(size_t) t].clips[(size_t) i] });
    }
    lastSolo.clear();
    for (auto it = loopMarks.begin(); it != loopMarks.end();)
        if (SongEdit::followClip(song, *it))
        {
            lastSolo.emplace_back(it->track, it->clip);
            ++it;
        }
        else
            it = loopMarks.erase(it);
    loopMarked = lastSolo;
}

// From the first to the end of the last looped note. False when none is left (deleted, or another project).
bool MainComponent::noteRange(double& lo, double& hi) const
{
    lo = 1.0e18;
    hi = -1.0;
    for (const auto& tr : song.tracks)   // (the marks move with their notes: moving or deleting tracks does not matter)
        for (const auto& c : tr.clips)
            for (const auto& n : c.notes)
                if (n.looped)
                {
                    lo = juce::jmin(lo, c.start + n.start);
                    hi = juce::jmax(hi, c.start + n.start + n.length);
                }
    if (hi < 0.0)
        return false;
    hi = juce::jmax(hi, lo + 0.25);
    return true;
}

std::shared_ptr<const Song> MainComponent::playbackSong() const
{
    auto copy = std::make_shared<Song>(song);
    double lo = 0.0, hi = 0.0;
    if (noteLoop && noteRange(lo, hi))   // everything but the looped notes falls silent
        for (auto& tr : copy->tracks)
            for (auto& c : tr.clips)
                for (auto& n : c.notes)
                {
                    n.muted = !n.looped;
                    if (n.looped)
                        c.muted = false;
                }
    return copy;
}

// Takes the looped marks off the song and every undo state of it, so that an undo cannot bring old ones back.
void MainComponent::dropLoopedMarks()
{
    auto drop = [](Song& s)
    {
        for (auto& tr : s.tracks)
            for (auto& c : tr.clips)
                clearLooped(c);
    };
    drop(song);
    drop(committed);
    for (auto* stack : { &undoStack, &redoStack })
        for (auto& s : *stack)
            drop(s);
}

void MainComponent::showLoopMarks()
{
    // Only a range set by hand is shown, and not while notes are looped (it is not in effect then; looped notes need no bar).
    const double lo = noteLoop ? -1.0 : markFrom, hi = noteLoop ? -1.0 : markTo;
    if (timeline.loopFrom != lo || timeline.loopTo != hi || timeline.noteLooping != noteLoop)
    {
        timeline.loopFrom = lo;
        timeline.loopTo = hi;
        timeline.noteLooping = noteLoop;
        stepSeq.noteLooping = noteLoop;
        timeline.repaint();
        stepSeq.repaint();
        pianoRoll.repaint();
    }
    pianoRoll.loopFrom = lo;
    pianoRoll.loopTo = hi;
    pianoRoll.noteLooping = noteLoop;
}

void MainComponent::setLoopMark(double beat, int what)
{
    if (sequencer.isRecording())
        return;
    stopNoteLoop();
    markProject = activeProjectKey();
    if (what == 0)
    {
        markFrom = beat;
        if (markTo <= markFrom)
            markTo = -1.0;
    }
    else if (what == 1)
    {
        markTo = beat + 1.0;   // the clicked beat is still part of the loop
        if (markFrom >= markTo)
            markFrom = -1.0;
    }
    else
        markFrom = markTo = -1.0;
    if (what != 2 && markFrom >= 0.0 && markTo > markFrom)   // both ends set: loop it
    {
        loopTag = 0;
        loopEnabled = true;
        loopButton.setToggleState(true, juce::dontSendNotification);
        if (!sequencer.isPlaying())
            seek(markFrom);
    }
    updateLoop();
    showLoopMarks();
    pianoRoll.repaint();
}

void MainComponent::startNoteLoop(int track, int clip, const std::vector<int>& notes)
{
    if (sequencer.isRecording() || !SongEdit::validClip(song, track, clip) || notes.empty())
        return;
    loopTag = 0;
    dropLoopedMarks();
    for (auto* s : { &song, &committed })   // (also the undo baseline: undoing an edit made during the loop keeps it)
        if (SongEdit::validClip(*s, track, clip))
        {
            auto& chosen = s->tracks[(size_t) track].clips[(size_t) clip].notes;
            for (int i : notes)
                if (i >= 0 && i < (int) chosen.size())
                    chosen[(size_t) i].looped = true;
        }
    noteLoop = true;
    markProject = activeProjectKey();
    double lo = 0.0, hi = 0.0;
    if (!noteRange(lo, hi))
    {
        noteLoop = false;
        return;
    }
    loopEnabled = true;
    loopButton.setToggleState(true, juce::dontSendNotification);
    sequencer.setSong(playbackSong());
    updateLoop();
    seek(lo);
    if (!sequencer.isPlaying())
        togglePlay();
    showLoopMarks();
    sayStatus("Looping only the selected notes. Switch Loop off to hear everything again.");
}

void MainComponent::stopNoteLoop()
{
    if (!noteLoop)
        return;
    noteLoop = false;
    loopEnabled = false;
    loopButton.setToggleState(false, juce::dontSendNotification);
    dropLoopedMarks();
    sequencer.setSong(playbackSong());
    updateLoop();
    showLoopMarks();
}

void MainComponent::updateLoop()
{
    if (sequencer.isRecording() && recLooping)
    {
        loopActive = true;
        sequencer.setLoop(true, recLoopLo, recLoopHi);   // fixed while recording
        return;
    }
    double lo = 0.0, hi = 0.0;
    if (markProject >= 0 && markProject != activeProjectKey())   // the range belongs to the project it was set in
    {
        markFrom = markTo = -1.0;
        markProject = -1;
        stopNoteLoop();
    }
    if (noteLoop && !noteRange(lo, hi))   // the looped notes are gone
        stopNoteLoop();
    showLoopMarks();
    followLoopClips();
    loopActive = loopEnabled && loopRange(lo, hi);
    {
        // The clips the loop is taken from get a LOOP label (not with a range set by hand, or looped notes).
        const auto looped = loopActive && !noteLoop && !(markFrom >= 0.0 && markTo > markFrom) ? lastSolo : std::vector<std::pair<int, int>>();
        const int headTrack = loopActive && !noteLoop ? loopedTrack() : -1;
        const int headLane = headTrack >= 0 ? loopTagLane : -1;
        if (looped != timeline.loopClips || headTrack != timeline.loopTrack || headLane != timeline.loopLane)
        {
            timeline.loopTrack = headTrack;
            timeline.loopLane = headLane;
            timeline.loopClips = looped;
            timeline.repaint();
        }
    }
    loopButton.setToggleState(loopButtonLit(), juce::dontSendNotification);
    sequencer.setLoop(loopActive, lo, hi);
    if (loopActive && sequencer.isPlaying() && !sequencer.isRecording())
    {
        const double pos = sequencer.getPositionBeats();
        if (pos >= hi + 1.0e-6)
            sequencer.setPositionBeats(lo);   // the loop changed under the play bar: back into it
    }
}

// "Loop section" in a section's menu: highlights its clips and switches Loop on; stopped, the play bar goes to its start.
void MainComponent::loopSection(int i)
{
    if (i < 0 || i >= (int) song.sections.size() || sequencer.isRecording())
        return;
    const auto clips = SongEdit::clipsInSection(song, song.sections[(size_t) i]);
    if (clips.empty())
        return;
    stopNoteLoop();
    markFrom = markTo = -1.0;   // the section replaces a range set by hand
    loopTag = 0;
    timeline.highlight(clips);
    lastSolo = clips;   // (also while another loop is running)
    loopEnabled = true;
    loopButton.setToggleState(true, juce::dontSendNotification);
    if (!sequencer.isPlaying())
        seek(song.sections[(size_t) i].start);
    updateLoop();
}

void MainComponent::toggleLoop()
{
    if (noteLoop)
    {
        stopNoteLoop();   // switching Loop off brings everything else back
        return;
    }
    // A whole track is meant (its header was clicked, or all its clips are highlighted): Loop goes on or off for the track.
    const int whole = trackForLoop(), lane = whole >= 0 ? laneForLoop(whole) : -1;
    const bool wholeLooped = whole >= 0 && loopEnabled && loopedTrack() == whole && loopTagLane == lane;
    if (lane >= 0 && loopEnabled && loopedTrack() == whole && loopTagLane < 0)   // a lane of a looped track: only it loses the flag
    {
        const auto all = SongEdit::clipsOfLane(song, whole, -1), mine = SongEdit::clipsOfLane(song, whole, lane);
        std::vector<std::pair<int, int>> rest;
        std::set_difference(all.begin(), all.end(), mine.begin(), mine.end(), std::back_inserter(rest));
        loopTag = 0;
        lastSolo = rest;
        loopEnabled = ! rest.empty();
        updateLoop();
        return;
    }
    if (whole >= 0 && ! wholeLooped && (loopEnabled || ! (markFrom >= 0.0 && markTo > markFrom)))
        return toggleLoopScope(whole, lane);
    // With Loop on, highlighted clips that have it lose it, and the others keep it. A clip without it gets the loop instead.
    if (! wholeLooped && loopEnabled && ! timeline.loopClips.empty())
    {
        auto wanted = timeline.allSelected();
        wanted.erase(std::remove_if(wanted.begin(), wanted.end(), [this](const std::pair<int, int>& p) { return ! SongEdit::validClip(song, p.first, p.second); }), wanted.end());
        auto looped = lastSolo;
        std::sort(looped.begin(), looped.end());
        std::sort(wanted.begin(), wanted.end());
        if (! wanted.empty() && wanted != looped)
        {
            std::vector<std::pair<int, int>> next = wanted;   // moves to the highlighted clips
            if (std::includes(looped.begin(), looped.end(), wanted.begin(), wanted.end()))
            {
                next.clear();   // taken off them
                std::set_difference(looped.begin(), looped.end(), wanted.begin(), wanted.end(), std::back_inserter(next));
            }
            loopTag = 0;   // (no longer a whole track or lane)
            lastSolo = next;
            loopButton.setToggleState(true, juce::dontSendNotification);
            updateLoop();
            return;
        }
    }
    loopEnabled = !loopEnabled;
    loopButton.setToggleState(loopEnabled, juce::dontSendNotification);
    updateLoop();
}

// Takes are clips of one track that lie on top of each other (every recording or loop pass gets its own lane).
static bool overlapsClip(const Clip& a, const Clip& b)
{
    return a.start < b.start + b.length - 1.0e-6 && b.start < a.start + a.length - 1.0e-6;
}

bool MainComponent::hasOtherTakes() const
{
    const int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (!SongEdit::validClip(song, t, i))
        return false;
    const auto& clips = song.tracks[(size_t) t].clips;
    for (int j = 0; j < (int) clips.size(); ++j)
        if (j != i && overlapsClip(clips[(size_t) i], clips[(size_t) j]))
            return true;
    return false;
}

// "This is the take I want": deletes the other clips of the track that overlap the highlighted one (undo brings them back).
void MainComponent::keepOnlySelectedTake()
{
    const int t = timeline.selectedClipTrack, i = timeline.selectedClip;
    if (tracksLocked() || !hasOtherTakes())
        return;
    const auto& clips = song.tracks[(size_t) t].clips;
    std::vector<std::pair<int, int>> others;
    int below = 0;
    for (int j = 0; j < (int) clips.size(); ++j)
        if (j != i && overlapsClip(clips[(size_t) i], clips[(size_t) j]))
        {
            others.emplace_back(t, j);
            if (j < i) ++below;
        }
    if (pianoRollOpen)
        closePianoRoll();
    if (SongEdit::deleteClips(song, others))
    {
        timeline.selectedClip = i - below;   // the kept take keeps its highlight
        timeline.extraSel.clear();
        publishSong();
    }
}


// ---- Sound settings of single clips (side panel) ---------------------------------------------------------------------
void MainComponent::openClipSoundPanel()
{
    clipPanelOpen = true;
    clipPanel.setVisible(true);
    resized();
    refreshClipPanel();
}

void MainComponent::closeClipSoundPanel()
{
    clipPanelOpen = false;
    clipPanel.setVisible(false);
    resized();
}

void MainComponent::clipSoundEdit(const juce::String& key, const std::function<void(LaneSettings&, const Track&, const Clip&)>& f)
{
    if (tracksLocked())
        return;
    const auto sel = timeline.allSelected();
    bool changed = false;
    for (const auto& [t, i] : sel)
        if (SongEdit::validClip(song, t, i))
        {
            auto& tr = song.tracks[(size_t) t];
            auto& clip = tr.clips[(size_t) i];
            f(clip.over, tr, clip);
            changed = true;
        }
    if (!changed)
        return;
    publishSong(key);
    syncEffects();
    timeline.repaint();
    refreshClipPanel();
}

// Shows what is highlighted in the panel (nothing is rebuilt while nothing changed).
void MainComponent::refreshClipPanel()
{
    if (!clipPanelOpen)
        return;
    ClipSoundPanel::Info info;
    int count = 0, first = -1, firstClip = -1;
    int onCount[4] = { 0, 0, 0, 0 };
    for (const auto& [t, i] : timeline.allSelected())
        if (SongEdit::validClip(song, t, i))
        {
            if (count++ == 0) { first = t; firstClip = i; }
            const auto& o = song.tracks[(size_t) t].clips[(size_t) i].over;
            onCount[0] += o.ownSound ? 1 : 0;
            onCount[1] += o.ownPan ? 1 : 0;
            onCount[2] += o.ownArp ? 1 : 0;
            onCount[3] += o.ownFx ? 1 : 0;
        }
    if (count > 0)
    {
        const auto& tr = song.tracks[(size_t) first];
        const auto& clip = tr.clips[(size_t) firstClip];
        const auto& lane = laneSettingsOf(tr, clip.lane);
        info.any = true;
        info.title = count == 1 ? juce::String("Clip: ") + (clip.name.empty() ? "Clip " + juce::String(firstClip + 1) : juce::String(clip.name)) : juce::String(count) + " clips";
        info.instrument = tr.instrument;
        auto& in = info.inherited;
        in.cutoff = lane.ownSound ? lane.cutoff : tr.cutoff;
        in.resonance = lane.ownSound ? lane.resonance : tr.resonance;
        in.env = lane.ownSound ? lane.env : tr.env;
        in.pan = lane.ownPan ? lane.pan : 0.0f;
        in.arp = lane.ownArp ? lane.arp : tr.arp;
        const auto& o = clip.over;
        info.own.cutoff = o.cutoff; info.own.resonance = o.resonance; info.own.env = o.env; info.own.pan = o.pan; info.own.arp = o.arp;
        const bool laneHas[4] = { lane.ownSound, lane.ownPan, lane.ownArp, lane.ownFx };
        {
            const auto& src = o.ownFx ? o.effects : (lane.ownFx ? lane.effects : tr.effects);   // (built-in effects only)
            for (const auto& e : src)
                if (e.type != EffectType::vst)
                    info.fx.push_back(e);
        }
        for (int k = 0; k < 4; ++k)
        {
            info.on[k] = onCount[k] == count;
            info.partial[k] = onCount[k] > 0 && onCount[k] < count;
            info.from[k] = laneHas[k] ? "lane " + juce::String(clip.lane + 1) : juce::String("the track");
        }
    }
    clipPanel.show(info);
}
