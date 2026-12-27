#pragma once

#include <atomic>
#include <cmath>
#include <map>
#include <memory>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include "../engine/Core.h"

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
        notes.clear();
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
    void setSound(const Track& sound)
    {
        song.tracks = { sound };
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
        if (! append)
            notes.clear();
        from = notes.empty() ? 0.0 : length();
        kept = notes.size();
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
    // The notes of the take, those of keys still down as long as they are so far.
    std::vector<Note> take() const
    {
        auto all = notes;
        if (isRecording())
            for (const auto& [pitch, h] : held)
                all.push_back({ h.first, juce::jmax(0.0625, position() - h.first), pitch, h.second });
        return all;
    }
    // Stops recording or playing. `grid` > 0: the take's notes are quantized to it.
    void stop(double grid = 0.0)
    {
        if (core == nullptr)
            return;
        if (core->isRecording())
        {
            collect();
            notes = take();
            held.clear();
            if (grid > 0.0)
                for (size_t i = kept; i < notes.size(); ++i)   // (what was there before stays as it is)
                {
                    auto& n = notes[i];
                    n.start = juce::jmax(0.0, std::round(n.start / grid) * grid);
                    n.length = juce::jmax(grid, std::round(n.length / grid) * grid);
                }
        }
        core->setRecording(false);
        core->setPlaying(false);
        core->setCountInEnd(-1.0e9);
        core->requestRelease();
    }
    // Whole bars up to the last note's end (at least one).
    double length() const
    {
        const double bar = song.barBeats();
        double end = 0.0;
        for (const auto& n : notes)
            end = juce::jmax(end, n.start + n.length);
        return juce::jmax(1.0, std::ceil(end / bar - 1.0e-6)) * bar;
    }
    bool hasTake() const { return ! notes.empty(); }
    // The sound with the take as its one clip.
    Track withClip() const
    {
        Track t = sound();
        Clip c;
        c.length = length();
        c.notes = notes;
        t.clips = { c };
        return t;
    }
    void play()
    {
        if (notes.empty())
            return;
        publish();
        core->setMetronome(false);
        core->setCountInEnd(-1.0e9);
        core->setPositionBeats(0.0);
        core->setPlaying(true);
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
        if (! notes.empty() && ! isRecording())
            s->tracks.front() = withClip();
        core->applySettings(*s);
        core->setSong(s, true);
    }

    std::unique_ptr<engine::Core> core;   // made on the first opening, then kept
    std::atomic<bool> active { false };
    Song song;
    std::vector<Note> notes;
    std::vector<engine::RecEvent> events;
    std::map<int, std::pair<double, float>> held;   // pitch -> start beat, velocity
    std::vector<engine::MidiEvent> liveEvents;
    double sampleRate = 44100.0, from = 0.0;
    size_t kept = 0;   // notes that were there before the running recording
    bool metronome = false;
};
