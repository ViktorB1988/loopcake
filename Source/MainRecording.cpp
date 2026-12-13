// Transport and recording: play, record, stop, taking the played notes into a new clip
#include "MainComponent.h"
#include "MainCommon.h"

// Where the audible material ends: the highlighted clips, else the clips of the unmuted (and soloed) tracks. -1 = there is none.
double MainComponent::playbackEnd() const
{
    double end = -1.0;
    bool anySolo = false;
    for (int t = 0; t < (int) song.tracks.size() && t < maxTracks; ++t)
        anySolo = anySolo || soloed[t];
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
            if (!song.tracks[(size_t) ti].mute && (!anySolo || soloed[ti]))
                for (const auto& c : song.tracks[(size_t) ti].clips)
                    end = juce::jmax(end, c.start + c.length);
    }
    return end;
}

void MainComponent::togglePlay()
{
    if (sequencer.isPlaying())
        stopAll();
    else
    {
        const double end = playbackEnd();
        if (end >= 0.0 && sequencer.getPositionBeats() >= end && !sequencer.isMetronomeOn())
            return;   // nothing left to play behind the end: the position line stays where it is
        sequencer.setPlaying(true);
    }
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
