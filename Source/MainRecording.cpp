// Transport and recording: play, record, stop, taking the played notes into a new clip
#include "MainComponent.h"
#include "MainCommon.h"
#include "../engine/SongEdit.h"

// Where the audible material ends: the end of the last clip of an unmuted (and soloed) track. -1 = there is none.
double MainComponent::playbackEnd() const
{
    double end = -1.0;
    if (SongEdit::validClip(song, clipSolo.first, clipSolo.second))
    {
        const auto& c = song.tracks[(size_t) clipSolo.first].clips[(size_t) clipSolo.second];
        return c.start + c.length;   // a clip played alone ends where it ends
    }
    bool anySolo = false;
    for (int t = 0; t < (int) song.tracks.size() && t < maxTracks; ++t)
        anySolo = anySolo || soloed[t] || soloedLanes[t] != 0;
    {
        for (int ti = 0; ti < (int) song.tracks.size(); ++ti)
            if (!song.tracks[(size_t) ti].mute && (!anySolo || soloed[ti] || soloedLanes[ti] != 0))
                for (const auto& c : song.tracks[(size_t) ti].clips)
                    end = juce::jmax(end, c.start + c.length);
    }
    return end;
}

// Why pressing Play would be silent (empty when something will be heard).
juce::String MainComponent::silenceReason() const
{
    auto audible = [](const Note& n) { return !n.muted; };
    auto countNotes = [&](const Clip& c) { return (int) std::count_if(c.notes.begin(), c.notes.end(), audible); };

    if (SongEdit::validClip(song, clipSolo.first, clipSolo.second))   // one clip is played alone
    {
        const auto& tr = song.tracks[(size_t) clipSolo.first];
        const auto& c = tr.clips[(size_t) clipSolo.second];
        if (c.notes.empty())  return "Nothing to play: the soloed clip has no notes.";
        if (clipSilent(tr, c) || tr.mute) return "Nothing to play: the soloed clip is muted.";
        return {};
    }

    bool anySolo = false;
    for (int t = 0; t < (int) song.tracks.size() && t < maxTracks; ++t)
        anySolo = anySolo || soloed[t] || soloedLanes[t] != 0;

    int total = 0, unmutedTracks = 0, afterSolo = 0, audibleNotes = 0;
    for (int t = 0; t < (int) song.tracks.size(); ++t)
    {
        const auto& tr = song.tracks[(size_t) t];
        for (int i = 0; i < (int) tr.clips.size(); ++i)
        {
            const auto& c = tr.clips[(size_t) i];
            const int n = (int) c.notes.size();
            total += n;
            if (n == 0 || tr.mute)
                continue;
            unmutedTracks += n;
            const bool soloOk = !anySolo || (t < maxTracks && (soloed[t] || ((soloedLanes[t] >> std::min(c.lane, 31)) & 1u) != 0));
            if (!soloOk)
                continue;
            afterSolo += n;
            if (!clipSilent(tr, c))
                audibleNotes += countNotes(c);
        }
    }
    if (total == 0)         return "Nothing to play: there are no notes yet. Record or draw some first.";
    if (unmutedTracks == 0) return "Nothing to play: every track that has notes is muted.";
    if (afterSolo == 0)     return "Nothing to play: the soloed track(s) have no notes.";
    if (audibleNotes == 0)  return "Nothing to play: all clips (or lanes / notes) with notes are muted.";
    return {};
}

void MainComponent::togglePlay()
{
    if (recorderOpen.load())   // (the controller's transport works the recorder then)
        return recorderPlay();
    if (stepRecording.load())
        stopStepRecording();
    if (sequencer.isPlaying())
        stopAll();
    else
    {
        // At the end (of the clip being edited in the step sequencer, or of everything): start again from the beginning.
        const double pos = sequencer.getPositionBeats();
        if (stepsOpen && SongEdit::validClip(song, stepSeq.getTrack(), stepSeq.getClip()))
        {
            const auto& c = song.tracks[(size_t) stepSeq.getTrack()].clips[(size_t) stepSeq.getClip()];
            if (pos >= c.start + c.length - 1.0e-6)
                sequencer.setPositionBeats(c.start);
        }
        else
        {
            const double end = playbackEnd();
            if (end >= 0.0 && pos >= end - 1.0e-6)
            {
                sequencer.setPositionBeats(0.0);   // at the end: start again from the beginning
            }
        }
        sequencer.setPlaying(true);
        if (const auto why = silenceReason(); why.isNotEmpty())
        {
            notices.clear("silent");   // (shown again even when it was closed before)
            notices.post("silent", why, NoticeBar::Kind::warning);   // pressed Play, but nothing can be heard: say why, at the top
            silentNoticeUntilMs = juce::Time::getMillisecondCounter() + 8000;
        }
    }
}

void MainComponent::toggleStepRecording()
{
    if (stepRecording.load())
    {
        stopStepRecording();
        return;
    }
    if (tracksLocked() || !stepsOpen || stepSeq.getTrack() < 0)
        return;
    if (sequencer.isPlaying() || sequencer.isRecording())
        stopAll();
    if (!trackActive)
    {
        trackActive = true;
        syncEngines();
    }
    // Every step recording starts a clip of its own: when the open clip already has steps, an empty copy of its size is
    // added on a new take lane, so the earlier pattern stays untouched next to it.
    if (SongEdit::validClip(song, stepSeq.getTrack(), stepSeq.getClip()))
    {
        const int t = stepSeq.getTrack();
        const auto old = song.tracks[(size_t) t].clips[(size_t) stepSeq.getClip()];
        if (!old.notes.empty())
        {
            Clip fresh;
            fresh.start = old.start;
            fresh.length = old.length;
            fresh.patternLength = old.patternLength;
            fresh.lane = newTakeLane(song.tracks[(size_t) t]);
            song.tracks[(size_t) t].clips.push_back(fresh);
            const int idx = (int) song.tracks[(size_t) t].clips.size() - 1;
            publishSong();
            timeline.selectedClipTrack = t;
            timeline.selectedClip = idx;
            timeline.extraSel.clear();
            stepSeq.setClip(t, idx);
            sequencer.setPositionBeats(fresh.start);
            timeline.repaint();
        }
    }
    // Start at the highlighted column, or at the beginning of the clip when the position line is somewhere else.
    if (SongEdit::validClip(song, stepSeq.getTrack(), stepSeq.getClip()))
    {
        const auto& c = song.tracks[(size_t) stepSeq.getTrack()].clips[(size_t) stepSeq.getClip()];
        const double pos = sequencer.getPositionBeats();
        if (pos < c.start - 1.0e-6 || pos >= c.start + c.length - 1.0e-6)
            sequencer.setPositionBeats(c.start);
    }
    stepHeld.clear();
    stepPending = false;
    stepRecording = true;
    stepSeq.recording = true;
    stepSeq.repaint();
}

void MainComponent::stopStepRecording()
{
    if (!stepRecording.load())
        return;
    stepRecording = false;
    stepSeq.recording = false;
    stepHeld.clear();
    stepPending = false;
    stepSeq.repaint();
}

void MainComponent::stepAdvance(int steps)
{
    const double g = stepSeq.gridBeats();   // one column
    const int t = stepSeq.getTrack();
    if (!SongEdit::validClip(song, t, stepSeq.getClip()))
    {
        // No clip yet: a rest simply moves the highlight (the clip appears with the first note).
        sequencer.setPositionBeats(sequencer.getPositionBeats() + g * steps);
        return;
    }
    auto& clips = song.tracks[(size_t) t].clips;
    auto& c = clips[(size_t) stepSeq.getClip()];
    const double length = c.patternLength > 0.0 ? c.patternLength : c.length;
    const double step = std::round((sequencer.getPositionBeats() - c.start) / g) + steps;
    if (step * g >= length - 1.0e-9)
    {
        if (c.patternLength > 0.0)
            return;   // a looped pattern has a fixed size
        // The clip is full: one more bar if the next clip is not in the way.
        double s = c.start, e = c.start + c.length + song.barBeats();
        clampClipExtent(clips, stepSeq.getClip(), s, e);
        if (e - s < c.length + song.barBeats() - 1.0e-9)
            return;
        c.length += song.barBeats();
        publishSong("steprec");
        timeline.repaint();
    }
    sequencer.setPositionBeats(c.start + step * g);
}

void MainComponent::stepBackspace()
{
    const double g = stepSeq.gridBeats();
    const int t = stepSeq.getTrack();
    if (!SongEdit::validClip(song, t, stepSeq.getClip()))
        return;
    auto& c = song.tracks[(size_t) t].clips[(size_t) stepSeq.getClip()];
    double step = std::round((sequencer.getPositionBeats() - c.start) / g);
    if (!stepPending)
        step -= 1.0;   // the highlight already moved on: the previous column is the one to clear
    stepPending = false;
    stepHeld.clear();
    if (step < 0.0)
        return;
    const double start = step * g;
    const auto before = c.notes.size();
    c.notes.erase(std::remove_if(c.notes.begin(), c.notes.end(), [&](const Note& n) { return std::abs(n.start - start) < 0.01; }), c.notes.end());
    if (c.notes.size() != before)
        publishSong("steprec");
    sequencer.setPositionBeats(c.start + start);
    timeline.repaint();
    stepSeq.repaint();
}

void MainComponent::stepRecordEvent(int pitch, float velocity, bool on)
{
    const double g = stepSeq.gridBeats();
    if (!stepRecording.load())
        return;
    if (!on)
    {
        stepHeld.erase(pitch);
        if (stepHeld.empty() && stepPending)
        {
            stepPending = false;
            stepAdvance(1);   // all keys are up: on to the next column
        }
        return;
    }

    const int t = stepSeq.getTrack();
    if (t < 0 || t >= (int) song.tracks.size() || tracksLocked())
        return;
    if (!SongEdit::validClip(song, t, stepSeq.getClip()))
    {
        const int idx = stepSeq.onCreateClip ? stepSeq.onCreateClip(t) : -1;
        if (idx < 0)
            return;
        stepSeq.setClip(t, idx);
        sequencer.setPositionBeats(song.tracks[(size_t) t].clips[(size_t) idx].start);
    }
    auto& c = song.tracks[(size_t) t].clips[(size_t) stepSeq.getClip()];
    const double step = juce::jmax(0.0, std::round((sequencer.getPositionBeats() - c.start) / g));
    const double start = step * g;
    const double length = c.patternLength > 0.0 ? c.patternLength : c.length;
    if (start >= length - 1.0e-9)
        return;
    stepHeld.insert(pitch);
    stepPending = true;
    for (const auto& n : c.notes)
        if (n.pitch == pitch && std::abs(n.start - start) < 0.01)
            return;   // already there
    Note n;
    n.start = start;
    n.length = juce::jmin(stepSeq.newStepLength(), length - start);
    n.pitch = pitch;
    n.velocity = juce::jlimit(0.05f, 1.0f, velocity);
    c.notes.push_back(n);
    publishSong("steprec");
    timeline.repaint();
    stepSeq.repaint();
}

// R: a short press records as usual (when the key is let go); holding it records "silently": the existing clips are not played.
void MainComponent::handleRecordKey()
{
    if (recLongFired)
        return;                      // still held after the long press fired
    if (sequencer.isRecording() || stepsOpen)
    {
        toggleRecord();              // stopping (or step entry) happens at once
        return;
    }
    if (rKeyDownMs == 0)
        rKeyDownMs = juce::jmax<juce::uint32>(1, juce::Time::getMillisecondCounter());
}

void MainComponent::pollRecordHold()
{
    constexpr juce::uint32 holdMs = 500;
    const auto now = juce::Time::getMillisecondCounter();
    if (mKeyDownMs != 0)
    {
        if (! juce::KeyPress::isKeyCurrentlyDown('M'))
        {
            mKeyDownMs = 0;
            if (tracksLocked() || timeline.allSelected().empty())   // (while recording no clip can be muted: the metronome stays reachable)
                sequencer.setMetronome(!sequencer.isMetronomeOn());
            else
                toggleMuteSelectedClips();   // mutes the highlighted clips; without any, the metronome (as in the web app)
        }
        else if (now - mKeyDownMs >= holdMs)
        {
            mKeyDownMs = 0;
            mLongFired = true;
            openMelodyRecorder();
        }
    }
    else if (mLongFired && ! juce::KeyPress::isKeyCurrentlyDown('M'))
        mLongFired = false;
    if (rKeyDownMs != 0)
    {
        if (!juce::KeyPress::isKeyCurrentlyDown('R'))
        {
            rKeyDownMs = 0;
            toggleRecord();          // let go before the long press: a normal recording
        }
        else if (now - rKeyDownMs >= holdMs && !sequencer.isRecording())
        {
            rKeyDownMs = 0;
            recLongFired = true;
            startRecording(true);
        }
    }
    else if (recLongFired && !recButton.isDown() && !juce::KeyPress::isKeyCurrentlyDown('R'))
        recLongFired = false;

    if (recButton.isDown() && !sequencer.isRecording() && !stepsOpen)
    {
        if (recBtnDownMs == 0)
            recBtnDownMs = juce::jmax<juce::uint32>(1, now);
        else if (now - recBtnDownMs >= holdMs && !recLongFired)
        {
            recLongFired = true;     // the click that follows the release is then ignored
            startRecording(true);
        }
    }
    else
        recBtnDownMs = 0;
}

void MainComponent::toggleRecord()
{
    if (recorderOpen.load())
        return recorderRecord();
    if (stepsOpen)
    {
        toggleStepRecording();   // with the step sequencer open, Record enters steps instead of recording in time
        return;
    }
    if (sequencer.isRecording())
        stopAll();
    else
        startRecording();
}

void MainComponent::startRecording(bool silent)
{
    if (finalizePending)
        return;
    if (!trackActive)
    {
        // Nothing is highlighted: record onto a new track instead of refusing.
        if ((int) song.tracks.size() >= maxTracks)
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Record",
                                                   "All " + juce::String(maxTracks) + " tracks are in use. Highlight a track (click it) to record onto it.");
            return;
        }
        addTrack();            // the new track becomes the active one
        trackActive = true;
        syncEngines();
        showNotesForTrack(armedTrack);
    }

    recBuffer.clear();
    sequencer.drainRecorded(recBuffer);
    recBuffer.clear();

    recTrack = armedTrack;
    recCutLane = -1;
    recCutMade = false;
    timeline.liveLaneOverride = -1;
    recLooping = false;
    recPasses = 0;
    recCommittedPasses = 0;
    {
        double lo = 0.0, hi = 0.0;
        if (loopEnabled && loopRange(lo, hi))
        {
            recLooping = true;
            recLoopLo = lo;
            recLoopHi = hi;
            const double at = sequencer.getPositionBeats();
            if (at < lo - 1.0e-9 || at >= hi - 1.0e-9)
                sequencer.setPositionBeats(lo);   // recording starts inside the loop
            sequencer.setLoop(true, lo, hi);
        }
    }
    recStartBeat = sequencer.getPositionBeats();
    {
        // A track that already has clips: this recording gets its own new take lane (also drawn live there); clips cut with S stay on it.
        const auto& trk = song.tracks[(size_t) recTrack];
        recCutLane = trk.clips.empty() ? 0 : newTakeLane(trk);
        timeline.liveLaneOverride = recLooping ? -1 : recCutLane;
    }
    heldAtRecStart.clear();   // a key that is already down when recording starts is recorded from the start
    for (int p = 0; p < 128; ++p)
        if (sequencer.isNoteHeld(p))
            heldAtRecStart.emplace_back(p, sequencer.lastVelocity(p) > 0.0f ? sequencer.lastVelocity(p) : 0.8f);
    if (countIn && !recLooping && !sequencer.isPlaying())   // no count-in when recording over a loop
    {
        sequencer.setCountInEnd(recStartBeat);                     // three clicks, then recording
        sequencer.setPositionBeats(recStartBeat - countInBeats);
    }

    sequencer.setSongSilent(silent);   // a long press on Record: nothing else is played while recording
    sequencer.setRecording(true);
    sequencer.setPlaying(true);
}

void MainComponent::stopAll()
{
    const bool wasRecording = sequencer.isRecording();
    recEndBeat = sequencer.getPositionBeats();
    if (wasRecording)
        recPasses = recLooping ? sequencer.getLoopPasses() : 0;
    sequencer.setPlaying(false);
    sequencer.setRecording(false);
    sequencer.setSongSilent(false);
    sequencer.setCountInEnd(-1.0e9);
    clearClipSolo();   // the temporary clip solo lasts for one playback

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

// S while recording: everything played so far becomes a clip (like at stop), and recording continues with a fresh take.
bool MainComponent::cutRecordingClip()
{
    if (!sequencer.isRecording() || recLooping || finalizePending || recTrack < 0 || recTrack >= (int) song.tracks.size())
        return false;
    const double now = sequencer.getPositionBeats();
    if (now <= recStartBeat + 1.0e-6)
        return true;   // nothing recorded yet
    sequencer.drainRecorded(recBuffer);
    auto notes = collectRecordedNotes(now);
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
        auto& tr = song.tracks[(size_t) recTrack];
        double first = notes.front().start, last = 0.0;
        for (auto& n : notes) { first = juce::jmin(first, n.start); last = juce::jmax(last, n.start + n.length); }
        Clip clip;
        bool startCovered = false;
        for (auto& c : tr.clips)
            if (recStartBeat >= c.start - 1.0e-9 && recStartBeat < c.start + c.length - 1.0e-9)
                startCovered = true;
        clip.start = juce::jmax(0.0, startCovered ? first : juce::jmin(recStartBeat, first));
        clip.length = juce::jmax(1.0, juce::jmax(last, now) - clip.start);
        for (auto n : notes) { n.start -= clip.start; clip.notes.push_back(n); }
        for (const auto& o : tr.clips)   // a clip of the start lane is in the way: this recording moves to a new take lane (and stays there)
            if (o.lane == recCutLane && o.start < clip.start + clip.length - 1.0e-9 && clip.start < o.start + o.length - 1.0e-9)
            {
                recCutLane = newTakeLane(tr);
                break;
            }
        clip.lane = recCutLane;
        recCutMade = true;
        timeline.liveLaneOverride = recCutLane;   // the running take is drawn on that lane as well
        tr.clips.push_back(std::move(clip));
        publishSong({}, true);
    }
    // Recording goes on: the next clip starts here; keys that are still down continue into it.
    timeline.liveLaneOverride = recCutLane;
    recBuffer.clear();
    recStartBeat = now;
    heldAtRecStart.clear();
    for (int p = 0; p < 128; ++p)
        if (sequencer.isNoteHeld(p))
            heldAtRecStart.emplace_back(p, sequencer.lastVelocity(p) > 0.0f ? sequencer.lastVelocity(p) : 0.8f);
    timeline.repaint();
    return true;
}

void MainComponent::finalizeRecording()
{
    finalizePending = false;
    timeline.liveLaneOverride = -1;
    sequencer.drainRecorded(recBuffer);

    const double recLength = recLoopHi - recLoopLo;
    auto notes = collectRecordedNotes(recLooping ? recEndBeat + recPasses * recLength : recEndBeat);   // absolute beats (with a loop: counted on over all passes)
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

    bool hadFresh = false;
    for (auto& tr : song.tracks)
        for (auto& c : tr.clips)
            if (c.fresh) { c.fresh = false; hadFresh = true; }

    if (!notes.empty() && recLooping)
    {
        // Loop recording: every pass over the loop becomes its own take (a clip on its own lane).
        auto& recClips = song.tracks[(size_t) juce::jmin(recTrack, (int) song.tracks.size() - 1)].clips;
        const auto passes = splitIntoPasses(notes, recLoopLo, recLength, recPasses);
        for (size_t pi = (size_t) recCommittedPasses; pi < passes.size(); ++pi)
        {
            const auto& pass = passes[pi];
            if (pass.empty())
                continue;
            Clip clip;
            clip.start = recLoopLo;
            clip.length = recLength;
            for (auto n : pass) { n.start -= recLoopLo; clip.notes.push_back(n); }
            if (pi == (size_t) recPasses)   // the pass that was still running when recording stopped: only as long as it was played
            {
                double last = 0.0;
                for (const auto& n : clip.notes) last = juce::jmax(last, n.start + n.length);
                clip.length = juce::jlimit(1.0, recLength, juce::jmax(last, recEndBeat - recLoopLo));
            }
            if (!recClips.empty())
                clip.lane = newTakeLane(song.tracks[(size_t) juce::jmin(recTrack, (int) song.tracks.size() - 1)]);
            recClips.push_back(std::move(clip));
        }
        publishSong();
    }
    else if (hadFresh)
        publishSong();
    else if (!notes.empty())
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
        if (recCutMade)
            clip.lane = recCutLane;   // S was pressed during this recording: the rest stays on the same lane
        else if (!recClips.empty())
            clip.lane = newTakeLane(song.tracks[(size_t) juce::jmin(recTrack, (int) song.tracks.size() - 1)]);   // every recording gets its own lane
        recClips.push_back(std::move(clip));
        publishSong();
    }

    // The position line stays where recording ended.
}

// Notes of one finished (or running) loop pass, folded into the loop and quantized like the final take.
std::vector<Note> MainComponent::recordedPassNotes(int pass)
{
    const double length = recLoopHi - recLoopLo;
    auto notes = collectRecordedNotes(recLoopLo + (pass + 1) * length);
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
    return splitIntoPasses(notes, recLoopLo, length, pass)[(size_t) pass];
}

// While a loop recording runs, every finished pass appears at once as its own take clip (silent until recording stops).
void MainComponent::commitLoopPasses()
{
    const int done = sequencer.getLoopPasses();
    if (recCommittedPasses >= done)
        return;
    auto& tr = song.tracks[(size_t) juce::jmin(recTrack, (int) song.tracks.size() - 1)];
    const double length = recLoopHi - recLoopLo;
    for (; recCommittedPasses < done; ++recCommittedPasses)
    {
        const auto pass = recordedPassNotes(recCommittedPasses);
        if (pass.empty())
            continue;
        Clip clip;
        clip.start = recLoopLo;
        clip.length = length;
        clip.fresh = true;
        for (auto n : pass) { n.start -= recLoopLo; clip.notes.push_back(n); }
        if (!tr.clips.empty())
            clip.lane = newTakeLane(tr);
        tr.clips.push_back(std::move(clip));
    }
    publishSong({}, true);
}

// Loop recording: the recorded notes count on over all passes ("virtual" beats). Cuts them into one list per pass,
// with the positions folded back into the loop (a note held across the loop end continues at the start of the next pass).
std::vector<std::vector<Note>> MainComponent::splitIntoPasses(const std::vector<Note>& virtualNotes, double lo, double length, int passes) const
{
    std::vector<std::vector<Note>> result((size_t) passes + 1);
    for (const auto& n : virtualNotes)
    {
        const double s = n.start, e = n.start + n.length;
        for (int k = 0; k <= passes; ++k)
        {
            const double ws = lo + k * length, we = ws + length;
            const double is = juce::jmax(s, ws), ie = juce::jmin(e, we);
            if (ie - is < 1.0e-6 && !(s >= ws && s < we))
                continue;
            Note piece = n;
            piece.start = is - k * length;
            piece.length = juce::jmax(0.0625, ie - is);
            if (is >= we - 1.0e-9)
                continue;
            result[(size_t) k].push_back(piece);
        }
    }
    return result;
}

void MainComponent::seek(double beat)
{
    if (sequencer.isRecording() || finalizePending)
        return;
    sequencer.setPositionBeats(beat);
}
