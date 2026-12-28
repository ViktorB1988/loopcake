#include "MainComponent.h"
#include "../engine/SongEdit.h"

// The Beat builder: a popup that makes a drum loop from what is played, or edits one that is on a drum track or in
// "Beats for inspiration".

namespace
{
    constexpr int maxEditBars = 8;   // more would not fit the grid

    // The bars the builder shows for a clip (a looped one: its pattern).
    int barsOf(const Clip& c, double barBeats)
    {
        return juce::jmax(1, (int) std::ceil((c.patternLength > 0.0 ? c.patternLength : c.length) / barBeats - 1.0e-6));
    }
}

void MainComponent::openBeatBuilder()
{
    Track sound;   // the active drum track's, else a new one's
    if (SongEdit::validTrack(song, armedTrack) && song.tracks[(size_t) armedTrack].instrument == Instrument::drums)
        sound = song.tracks[(size_t) armedTrack];
    else
    {
        sound.instrument = Instrument::drums;
        startingTone(sound.instrument, sound.cutoff, sound.resonance);
    }
    if (showBeatBuilder(std::move(sound)))
        beatShown("Beat builder", "Add to track");
}

void MainComponent::editBeatClip(int track, int clip)
{
    if (! SongEdit::validClip(song, track, clip) || song.tracks[(size_t) track].instrument != Instrument::drums)
        return;
    Clip c = song.tracks[(size_t) track].clips[(size_t) clip];
    if (barsOf(c, song.barBeats()) > maxEditBars)
        return sayStatus("The Beat builder takes up to 8 bars: edit this clip in the Steps view");
    if (! showBeatBuilder(song.tracks[(size_t) track]))
        return;
    beatTrack = track;
    beatClip = clip;
    beatMaker.load(c, barsOf(c, song.barBeats()));
    beatShown("Edit clip", "Put back into the clip");
}

void MainComponent::editBeat(int index)
{
    if (index < 0 || index >= (int) melodies.size())
        return;
    const Track saved = melodies[(size_t) index].sound;
    const auto id = melodies[(size_t) index].id;
    const Clip c = saved.clips.front();
    if (barsOf(c, song.barBeats()) > maxEditBars)
        return sayStatus("The Beat builder takes up to 8 bars");
    if (! showBeatBuilder(saved))
        return;
    beatEditId = id;
    beatMaker.load(c, barsOf(c, song.barBeats()));
    beatShown("Edit beat", "Add to track");
}

bool MainComponent::showBeatBuilder(Track sound)
{
    if (tracksLocked())
    {
        sayStatus("Can't open the Beat builder while recording or exporting");
        return false;
    }
    if (recorderOpen.load() || beatOpen.load())
        return false;
    if (sequencer.isPlaying())
        togglePlay();
    stopMelodyPreview();
    endInstrumentTrial();
    sound.clips.clear();
    sound.volumeAuto.clear();
    sound.laneAuto.clear();
    sound.mute = false;
    sound.autoSlot = -1;
    beatTrack = beatClip = -1;
    beatEditId.clear();
    beatMaker.open(sound, song.bpm, song.timeSigNum, song.timeSigDen, sequencer.getClickStep());
    sequencer.requestRelease();
    sequencer.divertTo = &beatMaker.input;
    beatOpen = true;
    return true;
}

void MainComponent::beatShown(const juce::String& title, const juce::String& addTip)
{
    beatSavedRevision = beatMaker.revision();
    beatPanel.setTarget(title, addTip);
    beatPanel.setVisible(true);
    beatPanel.toFront(false);
    beatPanel.opened();
    grabKeyboardFocus();
}

void MainComponent::closeBeatBuilder(bool keepQuestion)
{
    if (! beatOpen.load())
        return;
    if (keepQuestion && ! beatMaker.isEmpty() && beatMaker.revision() != beatSavedRevision)
    {
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Beat builder",
            "Close without saving? What you changed will be lost.", "Discard", "Keep", this,
            juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<MainComponent>(this)](int result)
            {
                if (result == 1 && safe != nullptr)
                    safe->closeBeatBuilder(false);
            }));
        return;
    }
    sequencer.divertTo = nullptr;
    beatOpen = false;
    beatMaker.close();
    beatPanel.closed();
    beatPanel.setVisible(false);
    grabKeyboardFocus();
}

// An edited clip gets its notes back. Else: to the active track if it plays drums, else to a new one, at the bar of the
// position line.
void MainComponent::addBeat()
{
    if (! beatOpen.load() || beatMaker.isEmpty() || tracksLocked())
        return;
    const double bar = song.barBeats();
    if (beatTrack >= 0)
    {
        if (! SongEdit::validClip(song, beatTrack, beatClip))
            return sayStatus("That clip is not there any more");
        auto& clips = song.tracks[(size_t) beatTrack].clips;
        auto& c = clips[(size_t) beatClip];
        const auto made = beatMaker.clip();
        if (beatMaker.loopBars() != barsOf(c, bar))   // another length was chosen
        {
            if (c.patternLength > 0.0)
            {
                c.patternLength = made.length;
                c.length = juce::jmax(c.length, made.length);
            }
            else
            {
                double a = c.start, b = c.start + made.length;
                clampClipExtent(clips, beatClip, a, b);
                if (b - a < made.length - 1.0e-6)
                    return sayStatus("There is a clip right behind this one: choose fewer bars");
                c.length = made.length;
            }
        }
        const double room = c.patternLength > 0.0 ? c.patternLength : c.length;
        c.notes.clear();
        for (const auto& n : made.notes)
            if (n.start < room - 1.0e-6)
                c.notes.push_back(n);
        publishSong();
        if (pianoRollOpen)
            pianoRoll.reload();
        if (stepsOpen)
            stepSeq.reload();
        timeline.repaint();
        closeBeatBuilder(false);
        return sayStatus("Clip updated");
    }
    const bool drums = SongEdit::validTrack(song, armedTrack) && song.tracks[(size_t) armedTrack].instrument == Instrument::drums;
    const double at = std::floor(sequencer.getPositionBeats() / bar + 1.0e-6) * bar;
    if (placeClip(beatMaker.sound(), beatMaker.clip(), drums ? armedTrack : (int) song.tracks.size(), 0, at))
    {
        closeBeatBuilder(false);
        sayStatus("Beat added");
    }
}

// Into "Beats for inspiration" (kept in the same file as the melodies, so it goes to the cloud with them).
void MainComponent::keepBeat()
{
    if (! beatOpen.load() || beatMaker.isEmpty())
        return;
    std::vector<Melody> kept;
    if (! Melodies::load(kept))
        return sayStatus("The melodies file cannot be read: the beat was not saved");
    Track sound = beatMaker.sound();
    sound.clips = { beatMaker.clip() };
    Melody* old = nullptr;
    int beats = 0;
    for (auto& m : kept)
    {
        if (beatEditId.isNotEmpty() && m.id == beatEditId)
            old = &m;
        beats += m.beat ? 1 : 0;
    }
    juce::StringArray rewritten;
    if (old != nullptr)
    {
        old->sound = sound;
        rewritten.add(old->id);
    }
    else
    {
        Melody m;
        m.sound = sound;
        m.beat = true;
        m.name = "Beat " + juce::String(beats + 1);
        m.id = juce::Uuid().toString();
        beatEditId = m.id;
        kept.insert(kept.begin(), std::move(m));
    }
    melodies = std::move(kept);
    if (! saveMelodies({}, rewritten))
        return;
    if (beatTrack < 0)
        closeBeatBuilder(false);   // (an edited clip still waits to be put back)
    sayStatus("Saved to Beats for inspiration");
}

// The Melodies / Beats buttons: open that list, or close it when it is the one shown.
void MainComponent::toggleInspiration(bool beats)
{
    if (melodiesOpen && melodyPanel.beats == beats)
        return showMelodies(false);
    melodyPanel.showKind(beats);
    showMelodies(true);
}
