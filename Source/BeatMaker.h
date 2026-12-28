#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include "../engine/Core.h"
#include "../engine/DrumKit.h"

// The engine of the Beat builder: a drum track of its own that goes round a loop of 1, 2 or 4 bars. What is played
// while it runs is put on the 16th where the position line was and stays in the loop. The project is not touched.
class BeatMaker : public juce::AudioSource
{
public:
    static constexpr double step = 0.25;   // a 16th, in beats

    struct Hit
    {
        int drum = 0;
        double at = 0.0;         // as played, in beats from the start of the loop (may be a little before it)
        float velocity = 0.8f;
        double liveFrom = 0.0;   // while running: not in the loop's song before this (else it would sound twice)
        // of a clip that is being edited: it stays exactly where it was
        bool kept = false, muted = false;
        double length = 0.0;     // 0: the usual
        std::uint64_t tone = 0;  // its own settings (see packDrumTone); 0: the pad's
    };
    enum class Starter { empty, rock, house, hipHop };

    juce::MidiMessageCollector input;   // live notes and pads arrive here (any thread)
    float swing = 0.0f, loose = 0.0f, strength = 1.0f;   // late off-beats 0..1, as played (not snapped) 0..1, loudness 0.4..1.3

    // Message thread. `sound`: a drum track without clips.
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
        hits.clear();
        history.clear();
        bars = 1;
        changes = 0;
        swing = loose = 0.0f;
        strength = 1.0f;
        core->setClickStep(clickStep);
        core->setArmedTrack(0);
        core->requestRelease();
        input.reset(sampleRate);
        active = true;
        start();
    }
    void close()
    {
        if (core == nullptr)
            return;
        stop();
        active = false;
    }

    // After open(): a beat that exists is taken up, `count` bars of it.
    void load(const Clip& clip, int count)
    {
        const bool was = isRunning();
        stop();
        bars = count;
        for (const auto& n : clip.notes)
            if (n.start >= 0.0 && n.start < length() - 1.0e-6)
                hits.push_back({ drumIndex(n.pitch), n.start, n.velocity, 0.0, true, n.muted, n.length, n.tone });
        if (was)
            start();
    }
    int revision() const { return changes; }   // counts what was done since open()

    // How loud a hit sounds (0..1); below 0: there is none.
    float velocity(int drum, int atStep) const
    {
        const int i = find(drum, atStep);
        return i < 0 ? -1.0f : noteOf(hits[(size_t) i]).velocity;
    }
    // Call beginVolume() once, then setVelocity() as often as the mouse moves: that is one undo step.
    void beginVolume() { remember(); }
    void setVelocity(int drum, int atStep, float v)
    {
        if (const int i = find(drum, atStep); i >= 0)
        {
            hits[(size_t) i].velocity = juce::jlimit(0.05f, 1.0f, v) / strength;
            ++changes;
            publish();
        }
    }

    // The hit's own settings (0: none). beginVolume() first, as for the volume.
    std::uint64_t tone(int drum, int atStep) const
    {
        const int i = find(drum, atStep);
        return i < 0 ? 0 : hits[(size_t) i].tone;
    }
    void setTone(int drum, int atStep, std::uint64_t t)
    {
        if (const int i = find(drum, atStep); i >= 0)
        {
            hits[(size_t) i].tone = t;
            ++changes;
            publish();
        }
    }

    bool isRunning() const { return core != nullptr && core->isPlaying(); }
    void start()
    {
        if (core == nullptr)
            return;
        stop();
        std::vector<engine::RecEvent> old;
        core->drainRecorded(old);
        publish();
        core->setCountInEnd(-1.0e9);
        core->setLoop(true, 0.0, length());
        core->setPositionBeats(0.0);
        core->setMetronome(metronome);
        core->setRecording(true);   // (only so that what is played comes back with its position)
        core->setPlaying(true);
    }
    void stop()
    {
        if (core == nullptr)
            return;
        core->setRecording(false);
        core->setPlaying(false);
        core->requestRelease();
        for (auto& h : hits)
            h.liveFrom = 0.0;
        undoPass = -1;
        publish();
    }

    double bpm() const { return song.bpm; }
    void setBpm(double bpm)
    {
        const bool was = isRunning();
        stop();
        song.bpm = bpm;
        publish();
        if (was)
            start();
    }
    void setMetronome(bool on)
    {
        metronome = on;
        if (core != nullptr)
            core->setMetronome(on);
    }

    int loopBars() const { return bars; }
    double length() const { return bars * song.barBeats(); }
    int steps() const { return (int) std::lround(length() / step); }
    int stepsPerBar() const { return (int) std::lround(song.barBeats() / step); }
    // A longer loop repeats what there is; a shorter one keeps its beginning.
    void setBars(int count)
    {
        if (count == bars || core == nullptr)
            return;
        const bool was = isRunning();
        stop();
        remember();
        const double old = length();
        bars = count;
        const auto before = hits;
        for (int k = 1; k * old < length() - 1.0e-6; ++k)
            for (auto h : before)
            {
                h.at += k * old;
                hits.push_back(h);
            }
        hits.erase(std::remove_if(hits.begin(), hits.end(), [this](const Hit& h) { return stepOf(h.at) >= steps() || h.at >= length(); }),
                   hits.end());
        publish();
        if (was)
            start();
    }

    // Lets a drum be heard without it becoming part of the loop (channel 16: see collect).
    void audition(int drum, float velocity = 0.8f, std::uint64_t tone = 0)
    {
        auditionTone = tone;
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        for (auto m : { juce::MidiMessage::noteOn(16, drumFirstNote + drum, velocity), juce::MidiMessage::noteOff(16, drumFirstNote + drum) })
        {
            m.setTimeStamp(now);
            input.addMessageToQueue(m);
        }
    }
    // Plays a drum (a pad): heard at once, and part of the loop when it runs.
    void tap(int drum, float velocity)
    {
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        for (auto m : { juce::MidiMessage::noteOn(1, drumFirstNote + drum, velocity), juce::MidiMessage::noteOff(1, drumFirstNote + drum) })
        {
            m.setTimeStamp(now);
            input.addMessageToQueue(m);
        }
    }
    // Call now and then. `latency`: beats between a sound being rendered and heard. True: the loop changed.
    bool collect(double latency)
    {
        if (! isRunning())
            return false;
        std::vector<engine::RecEvent> fresh;
        core->drainRecorded(fresh);
        const double perBeat = 60.0 / song.bpm * sampleRate, len = length();
        bool changed = false;
        for (const auto& e : fresh)
        {
            const juce::MidiMessage m(e.data, 3);
            if (! m.isNoteOn() || m.getChannel() == 16)   // (only heard, see audition)
                continue;
            // (a live note is rendered one audio block after it is played)
            const double beat = juce::jmax(0.0, ((double) e.samplePos - blockSamples.load()) / perBeat - latency);
            const auto pass = (int) std::floor((beat + early) / len);
            if (pass != undoPass)   // one undo step for each time round
            {
                history.push_back(hits);
                undoPass = pass;
            }
            Hit h { drumIndex(m.getNoteNumber()), beat - pass * len, m.getFloatVelocity(), 0.0 };
            h.liveFrom = pass * len + startOf(h) + 0.03;
            put(h);
            ++changes;
            changed = true;
        }
        const double now = virtualPosition();
        bool due = false;
        for (auto& h : hits)
            if (h.liveFrom > 0.0 && h.liveFrom <= now)
            {
                h.liveFrom = 0.0;
                due = true;
            }
        if (due)
            publish();
        return changed;
    }

    bool isEmpty() const { return hits.empty(); }
    bool has(int drum, int atStep) const { return find(drum, atStep) >= 0; }
    bool hasDrum(int drum) const
    {
        return std::any_of(hits.begin(), hits.end(), [drum](const Hit& h) { return h.drum == drum; });
    }
    void toggle(int drum, int atStep)
    {
        remember();
        if (const int i = find(drum, atStep); i >= 0)
            hits.erase(hits.begin() + i);
        else
            hits.push_back({ drum, atStep * step, 0.8f, 0.0 });
        publish();
    }
    // A hit goes to another step and / or drum, keeping how hard and how exactly it was played. One there is replaced.
    void move(int drum, int atStep, int toDrum, int toStep)
    {
        int i = find(drum, atStep);
        if (i < 0 || (drum == toDrum && atStep == toStep) || toDrum < 0 || toDrum >= drumPads || toStep < 0 || toStep >= steps())
            return;
        remember();
        if (const int old = find(toDrum, toStep); old >= 0)
        {
            hits.erase(hits.begin() + old);
            if (old < i)
                --i;
        }
        auto& h = hits[(size_t) i];
        h.drum = toDrum;
        h.at += (toStep - atStep) * step;
        h.liveFrom = 0.0;
        publish();
    }
    void erase(int drum)
    {
        if (! hasDrum(drum))
            return;
        remember();
        hits.erase(std::remove_if(hits.begin(), hits.end(), [drum](const Hit& h) { return h.drum == drum; }), hits.end());
        publish();
    }
    // A basic beat to start from, in place of what there is.
    void start(Starter s)
    {
        remember();
        hits.clear();
        const auto every = [this](int drum, std::initializer_list<int> at, float velocity)
        {
            for (int bar = 0; bar < bars; ++bar)
                for (int i : at)
                    if (i < stepsPerBar())
                        hits.push_back({ drum, (bar * stepsPerBar() + i) * step, velocity, 0.0 });
        };
        enum { kick = 0, snare = 1, clap = 3, closedHat = 4, openHat = 5 };
        if (s == Starter::rock)
        {
            every(kick, { 0, 8, 10 }, 0.85f);
            every(snare, { 4, 12 }, 0.85f);
            every(closedHat, { 0, 2, 4, 6, 8, 10, 12, 14 }, 0.65f);
        }
        else if (s == Starter::house)
        {
            every(kick, { 0, 4, 8, 12 }, 0.9f);
            every(clap, { 4, 12 }, 0.8f);
            every(openHat, { 2, 6, 10, 14 }, 0.65f);
        }
        else if (s == Starter::hipHop)
        {
            every(kick, { 0, 7, 10 }, 0.9f);
            every(snare, { 4, 12 }, 0.85f);
            every(closedHat, { 0, 2, 4, 6, 8, 10, 12, 14 }, 0.55f);
        }
        publish();
    }
    bool canUndo() const { return ! history.empty(); }
    void undo()
    {
        if (history.empty())
            return;
        hits = std::move(history.back());
        history.pop_back();
        for (auto& h : hits)
            h.liveFrom = 0.0;
        undoPass = -1;
        ++changes;
        publish();
    }
    void feelChanged() { ++changes; publish(); }   // after swing, loose or strength

    // Where the loop is (beats).
    double position() const { return isRunning() ? core->getSmoothPositionBeats() : 0.0; }
    // The notes as they sound.
    std::vector<Note> notes() const
    {
        std::vector<Note> all;
        for (const auto& h : hits)
            all.push_back(noteOf(h));
        return all;
    }
    const Track& sound() const { return song.tracks.front(); }
    Clip clip() const
    {
        Clip c;
        c.length = length();
        c.notes = notes();
        std::sort(c.notes.begin(), c.notes.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
        return c;
    }

    void prepareToPlay(int, double sr) override
    {
        sampleRate = sr;
        input.reset(sr);
        liveEvents.reserve(512);
        if (core != nullptr)
            core->prepare(sr);
    }
    void releaseResources() override {}
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        info.clearActiveBufferRegion();
        if (! active.load())
            return;
        blockSamples = info.numSamples;
        juce::MidiBuffer live;
        input.removeNextBlockOfMessages(live, info.numSamples);
        liveEvents.clear();
        for (const auto meta : live)
            if (meta.numBytes >= 1 && meta.numBytes <= 3)
            {
                liveEvents.push_back({ meta.samplePosition, meta.data[0], meta.numBytes > 1 ? meta.data[1] : (juce::uint8) 0,
                                       meta.numBytes > 2 ? meta.data[2] : (juce::uint8) 0 });
                if ((meta.data[0] & 0x0f) == 15)   // only listened to (channel 16)
                    liveEvents.back().tone = auditionTone.load();
            }
        float* channels[engine::AudioView::maxChannels];
        const int count = juce::jmin(engine::AudioView::maxChannels, info.buffer->getNumChannels());
        for (int c = 0; c < count; ++c)
            channels[c] = info.buffer->getWritePointer(c, info.startSample);
        core->render(channels, count, info.numSamples, liveEvents, nullptr);
    }

private:
    // The step a hit belongs to: the one the line is in, or the next one when it was only just too early for that.
    static constexpr double early = step * 0.25;
    static int stepOf(double at) { return (int) std::floor((at + early) / step); }
    int find(int drum, int atStep) const
    {
        for (int i = 0; i < (int) hits.size(); ++i)
            if (hits[(size_t) i].drum == drum && stepOf(hits[(size_t) i].at) == atStep)
                return i;
        return -1;
    }
    void put(const Hit& h)
    {
        if (const int i = find(h.drum, stepOf(h.at)); i >= 0)
            hits[(size_t) i] = h;
        else
            hits.push_back(h);
    }
    double startOf(const Hit& h) const
    {
        if (h.kept)
            return h.at;
        const int s = stepOf(h.at);
        double start = s * step + loose * (h.at - s * step) + (s % 2 != 0 ? swing * step * 0.5 : 0.0);
        if (start < 0.0)
            start += length();
        return start;
    }
    Note noteOf(const Hit& h) const
    {
        Note n;
        n.start = startOf(h);
        n.length = h.length > 0.0 ? h.length : juce::jmax(0.0625, juce::jmin(step * 0.8, length() - n.start));
        n.muted = h.muted;
        n.tone = h.tone;
        n.pitch = drumFirstNote + h.drum;
        n.velocity = juce::jlimit(0.05f, 1.0f, h.velocity * strength);
        return n;
    }
    double virtualPosition() const { return core->getLoopPasses() * length() + core->getPositionBeats(); }
    void remember()
    {
        history.push_back(hits);
        undoPass = -1;
        ++changes;
    }
    void publish()
    {
        if (core == nullptr)
            return;
        auto s = std::make_shared<Song>(song);
        Clip c;
        c.length = length();
        for (const auto& h : hits)
            if (h.liveFrom <= 0.0)
                c.notes.push_back(noteOf(h));
        std::sort(c.notes.begin(), c.notes.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
        s->tracks.front().clips = { c };
        core->applySettings(*s);
        core->setSong(s, true);
    }

    std::unique_ptr<engine::Core> core;
    std::atomic<bool> active { false };
    Song song;
    std::vector<Hit> hits;
    std::vector<std::vector<Hit>> history;
    std::vector<engine::MidiEvent> liveEvents;
    double sampleRate = 44100.0;
    int bars = 1, undoPass = -1, changes = 0;
    std::atomic<int> blockSamples { 0 };
    std::atomic<std::uint64_t> auditionTone { 0 };
    bool metronome = true;
};
