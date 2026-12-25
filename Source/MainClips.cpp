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

void MainComponent::toggleArpSelectedClips()
{
    const auto sel = timeline.allSelected();
    if (tracksLocked() || sel.empty())
        return;
    bool allOn = true;
    for (const auto& [t, i] : sel)
        if (SongEdit::validClip(song, t, i) && !song.tracks[(size_t) t].clips[(size_t) i].arp)
            allOn = false;
    for (const auto& [t, i] : sel)
        if (SongEdit::validClip(song, t, i))
            song.tracks[(size_t) t].clips[(size_t) i].arp = !allOn;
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
        bool allArp = true;
        for (const auto& [t, i] : sel)
            if (SongEdit::validClip(song, t, i) && !song.tracks[(size_t) t].clips[(size_t) i].arp)
                allArp = false;
        m.addItem(196, "Arpeggiate (ARP)", true, allArp);   // uses the ARP settings of the clip's lane / track
        m.addItem(198, "Override sound settings...", true, clipPanelOpen);
    }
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
    if (clipboardProjectKey != activeProjectKey())   // copied in another project: same place, on the highlighted track
    {
        auto group = clipboardGroup;
        if (group.size() <= 1)
            group = { { clipboardTrack, clipboardClip } };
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

// Several clips keep their distances, tracks and lanes relative to the first; a single one goes onto the clicked lane.
// A clip that would run into another one moves on to just behind it.
void MainComponent::pasteClipAt(int track, int lane, double beat)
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
    if (const int k = SongEdit::sectionOfClips(song, lastSolo); k >= 0)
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

void MainComponent::updateLoop()
{
    if (sequencer.isRecording() && recLooping)
    {
        loopActive = true;
        sequencer.setLoop(true, recLoopLo, recLoopHi);   // fixed while recording
        return;
    }
    double lo = 0.0, hi = 0.0;
    loopActive = loopEnabled && loopRange(lo, hi);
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
