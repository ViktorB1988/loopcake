#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <memory>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include "../engine/Core.h"
#include "../engine/SongEdit.h"

// The engine of the melody recorder: one track of its own that the keys play while the recorder is open, with a
// count-in, a click, recording and playing back. The project is not touched.
class MelodyRecorder : public juce::AudioSource
{
public:
    static constexpr double countBeats = 3.0;   // three clicks before the take, as in the project

    juce::MidiMessageCollector input;   // live notes arrive here (any thread)

    // Message thread. `sound`: a track without clips.
    void open(const Track& sound, double bpm, int num, int den, double clickStep)
    {
        if (core == nullptr)
        {
            core = std::make_unique<engine::Core>();
            core->prepare(sampleRate);
        }
        song = Song();
        song.bpm = bpm;
        song.timeSigNum = num;
        song.timeSigDen = den;
        song.tracks = { sound };
        song.tracks.front().clips.clear();
        notes.clear();
        undos.clear();
        redos.clear();
        original = Track();
        editing = soundChanged = false;
        core->setClickStep(clickStep);
        core->setRecording(false);
        core->setPlaying(false);
        core->setArmedTrack(0);
        core->requestRelease();
        publish();
        input.reset(sampleRate);
        active = true;
    }
    void close()
    {
        if (core == nullptr)
            return;
        active = false;
        core->setRecording(false);
        core->setPlaying(false);
    }
    // After open(): a saved melody is taken up to be edited. `saved` is its track with the one clip.
    void load(const Track& saved)
    {
        original = saved;
        editing = true;
        auto& clips = song.tracks.front().clips;
        clips.clear();
        if (! saved.clips.empty())
        {
            Clip c = saved.clips.front();
            bakeLoop(c);
            c.start = 0.0;
            c.lane = 0;
            c.muted = false;
            clips.push_back(std::move(c));
        }
        publish();
    }
    void setSound(const Track& sound)
    {
        auto clips = std::move(song.tracks.front().clips);
        song.tracks = { sound };
        song.tracks.front().clips = std::move(clips);
        soundChanged = true;
        publish();
    }
    const Track& sound() const { return song.tracks.front(); }
    double bpm() const { return song.bpm; }
    void setBpm(double bpm)   // not while recording or playing
    {
        if (core == nullptr || core->isPlaying())
            return;
        song.bpm = bpm;
        publish();
    }
    void setMetronome(bool on) { metronome = on; }

    bool isRecording() const { return core != nullptr && core->isRecording(); }
    bool isPlaying() const { return core != nullptr && core->isPlaying() && ! core->isRecording(); }
    double position() const { return core != nullptr ? core->getSmoothPositionBeats() : 0.0; }

    // A new take, or (`append`) more of it: that starts behind its last bar, and the count-in plays what leads up to there.
    void record(bool append)
    {
        before = clips();
        if (! append)
            song.tracks.front().clips.clear();
        const double bar = song.barBeats();
        from = clips().empty() ? 0.0 : std::ceil(length() / bar - 1.0e-6) * bar;
        notes.clear();
        events.clear();
        held.clear();
        core->setPlaying(false);
        core->drainRecorded(events);
        events.clear();
        publish();   // (with what there is already; of a new take nothing)
        core->setMetronome(metronome);
        core->setPositionBeats(from - countBeats);
        core->setCountInEnd(from);
        core->setRecording(true);
        core->setPlaying(true);
    }
    double recordingFrom() const { return from; }
    // While recording, call now and then: the notes so far come up in `take`.
    void collect()
    {
        if (core == nullptr || ! core->isRecording())
            return;
        std::vector<engine::RecEvent> fresh;
        core->drainRecorded(fresh);
        const double perBeat = 60.0 / song.bpm * sampleRate;
        for (const auto& e : fresh)
        {
            const juce::MidiMessage m(e.data, 3);
            const double beat = (double) e.samplePos / perBeat;
            if (m.isNoteOn())   // (pressed during the count-in and still held: starts with the take)
                held[m.getNoteNumber()] = { juce::jmax(from, beat), m.getFloatVelocity() };
            else if (m.isNoteOff())
                if (auto it = held.find(m.getNoteNumber()); it != held.end())
                {
                    if (beat > from)
                        notes.push_back({ it->second.first, juce::jmax(0.0625, beat - it->second.first), it->first, it->second.second });
                    held.erase(it);
                }
        }
    }
    const std::vector<Clip>& clips() const { return song.tracks.front().clips; }   // the pieces of the take, in order
    // All notes where they are in the take, those of keys still down as long as they are so far.
    std::vector<Note> take() const
    {
        std::vector<Note> all;
        for (const auto& c : clips())
            for (auto n : c.notes)
            {
                n.start += c.start;
                all.push_back(n);
            }
        all.insert(all.end(), notes.begin(), notes.end());
        if (isRecording())
            for (const auto& [pitch, h] : held)
                all.push_back({ h.first, juce::jmax(0.0625, position() - h.first), pitch, h.second });
        return all;
    }
    // Stops recording or playing. `grid` > 0: the recorded notes are quantized to it.
    void stop(double grid = 0.0)
    {
        if (core == nullptr)
            return;
        const bool wasRecording = core->isRecording();
        if (wasRecording)
        {
            collect();
            for (const auto& [pitch, h] : held)
                notes.push_back({ h.first, juce::jmax(0.0625, position() - h.first), pitch, h.second });
            held.clear();
        }
        core->setRecording(false);
        core->setPlaying(false);
        core->setCountInEnd(-1.0e9);
        core->requestRelease();
        if (wasRecording)
            keepRecording(grid);
    }
    // Where the take ends (a bar, when there is nothing).
    double length() const
    {
        double end = 0.0;
        for (const auto& c : clips())
            end = juce::jmax(end, c.start + c.length);
        return end > 0.0 ? end : song.barBeats();
    }
    bool hasTake() const
    {
        for (const auto& c : clips())
            if (! c.notes.empty())
                return true;
        return false;
    }
    // Is there something that would be lost?
    bool changed() const { return editing ? soundChanged || ! undos.empty() : hasTake(); }
    bool isEditing() const { return editing; }
    // A plugin's melody is heard here with another sound, but keeps its own unless one is chosen.
    bool keepsPlugin() const { return editing && ! soundChanged && original.instrument == Instrument::vst; }
    // The sound with all pieces joined into its one clip, which starts where the first piece does.
    Track withClip() const
    {
        Track t = keepsPlugin() ? original : sound();
        Clip c;
        if (! clips().empty())
        {
            c = clips().front();
            const double first = c.start;
            c.start = 0.0;
            c.length = length() - first;
            c.notes.clear();
            for (const auto& piece : clips())
                for (auto n : piece.notes)
                {
                    n.start += piece.start - first;
                    c.notes.push_back(n);
                }
        }
        t.clips = { c };
        return t;
    }

    // Cuts the piece under `beat` in two (to a quarter beat). False: there is nothing to cut there.
    bool cut(double beat)
    {
        if (isRecording())
            return false;
        for (int i = 0; i < (int) clips().size(); ++i)
        {
            auto was = clips();
            if (SongEdit::splitClip(song, 0, i, beat))
            {
                remember(std::move(was));
                auto& all = song.tracks.front().clips;
                std::sort(all.begin(), all.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
                publish();
                return true;
            }
        }
        return false;
    }
    // Removes a piece; the others stay where they are.
    bool remove(int index)
    {
        if (isRecording() || index < 0 || index >= (int) clips().size())
            return false;
        remember(clips());
        auto& all = song.tracks.front().clips;
        all.erase(all.begin() + index);
        publish();
        core->requestRelease();
        return true;
    }
    bool canUndo() const { return ! undos.empty(); }
    bool undo() { return step(undos, redos); }
    bool redo() { return step(redos, undos); }

    void play(double start = 0.0)
    {
        if (clips().empty())
            return;
        publish();
        core->setMetronome(false);
        core->setCountInEnd(-1.0e9);
        core->setPositionBeats(start >= 0.0 && start < length() - 1.0e-6 ? start : 0.0);
        core->setPlaying(true);
    }
    void seek(double beat)   // while playing
    {
        if (! isPlaying())
            return;
        core->requestRelease();
        core->setPositionBeats(beat);
    }
    bool playedToEnd() const { return isPlaying() && position() > length() + 0.5; }

    void prepareToPlay(int, double sr) override
    {
        sampleRate = sr;
        input.reset(sr);
        liveEvents.reserve(512);   // (not on the audio thread)
        if (core != nullptr)
            core->prepare(sr);
    }
    void releaseResources() override {}
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        info.clearActiveBufferRegion();
        if (! active.load())
            return;
        juce::MidiBuffer live;
        input.removeNextBlockOfMessages(live, info.numSamples);
        liveEvents.clear();
        for (const auto meta : live)
            if (meta.numBytes >= 1 && meta.numBytes <= 3)
                liveEvents.push_back({ meta.samplePosition, meta.data[0], meta.numBytes > 1 ? meta.data[1] : (juce::uint8) 0,
                                       meta.numBytes > 2 ? meta.data[2] : (juce::uint8) 0 });
        float* channels[engine::AudioView::maxChannels];
        const int count = juce::jmin(engine::AudioView::maxChannels, info.buffer->getNumChannels());
        for (int c = 0; c < count; ++c)
            channels[c] = info.buffer->getWritePointer(c, info.startSample);
        core->render(channels, count, info.numSamples, liveEvents, nullptr);
    }

private:
    void publish()
    {
        auto s = std::make_shared<Song>(song);
        core->applySettings(*s);
        core->setSong(s, true);
    }
    // The notes just recorded become a piece of their own.
    void keepRecording(double grid)
    {
        if (grid > 0.0)
            for (auto& n : notes)
            {
                n.start = juce::jmax(from, std::round(n.start / grid) * grid);
                n.length = juce::jmax(grid, std::round(n.length / grid) * grid);
            }
        if (! notes.empty())
        {
            const double bar = song.barBeats();
            double end = from + bar;
            for (const auto& n : notes)
                end = juce::jmax(end, n.start + n.length);
            Clip c;
            c.start = from;
            c.length = std::ceil((end - from) / bar - 1.0e-6) * bar;
            c.notes = notes;
            for (auto& n : c.notes)
                n.start -= from;
            song.tracks.front().clips.push_back(std::move(c));
        }
        if (! notes.empty() || clips().size() != before.size())   // (else nothing is different)
            remember(std::move(before));
        before.clear();
        notes.clear();
        publish();
    }
    void remember(std::vector<Clip> was)
    {
        undos.push_back(std::move(was));
        redos.clear();
    }
    bool step(std::vector<std::vector<Clip>>& back, std::vector<std::vector<Clip>>& forth)
    {
        if (isRecording() || back.empty())
            return false;
        forth.push_back(clips());
        song.tracks.front().clips = std::move(back.back());
        back.pop_back();
        publish();
        core->requestRelease();
        return true;
    }

    std::unique_ptr<engine::Core> core;   // made on the first opening, then kept
    std::atomic<bool> active { false };
    Song song;
    std::vector<Note> notes;   // of the running recording, where they are in the take
    std::vector<Clip> before;  // the pieces when it began
    std::vector<std::vector<Clip>> undos, redos;
    Track original;            // the melody being edited, as saved
    bool editing = false, soundChanged = false;
    std::vector<engine::RecEvent> events;
    std::map<int, std::pair<double, float>> held;   // pitch -> start beat, velocity
    std::vector<engine::MidiEvent> liveEvents;
    double sampleRate = 44100.0, from = 0.0;
    bool metronome = false;
};
