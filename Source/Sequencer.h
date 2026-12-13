#pragma once

#include <atomic>
#include <memory>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include "Effects.h"
#include "Song.h"
#include "../engine/DrumEngine.h"
#include "../engine/PianoEngine.h"
#include "../engine/SynthEngine.h"
#include "../engine/ToneEngine.h"
#include "../engine/Arpeggiator.h"
#include "../engine/Metronome.h"
#include "../engine/Mix.h"
#include "../engine/Scheduler.h"

// One recorded MIDI note event, stamped with its position in samples on the transport.
struct RecEvent
{
    juce::int64 samplePos = 0;
    juce::uint8 data[3] {};
};

// Audio-thread engine: transport, song playback, metronome, live MIDI and recording capture.
// Every track has its own synth; live MIDI goes to the armed track.
// The message thread controls it through atomics and an immutable Song snapshot.
using engine::SynthEngine;
using engine::DrumEngine;
using engine::PianoEngine;
using engine::ToneEngine;
using engine::SynthParams;

class Sequencer : public juce::AudioSource
{
public:
    Sequencer();

    SynthEngine synths[maxTracks];
    DrumEngine drums[maxTracks];   // each track plays through one of the three engines,
    PianoEngine pianos[maxTracks]; // chosen by setInstrument
    ToneEngine tones[maxTracks];   // bass, organ, pluck, strings, bell, lead

    // --- message thread API
    float lastVelocity(int pitch) const { return heldVelocity[pitch & 127].load(); }
    bool isNoteHeld(int pitch) const { return (held[pitch >> 6].load() >> (pitch & 63)) & 1u; }

    void addLiveMidi(juce::MidiMessage m)
    {
        if (m.isNoteOn())
        {
            heldVelocity[m.getNoteNumber()] = m.getFloatVelocity();
            held[m.getNoteNumber() >> 6].fetch_or(1ull << (m.getNoteNumber() & 63));
        }
        else if (m.isNoteOff())
            held[m.getNoteNumber() >> 6].fetch_and(~(1ull << (m.getNoteNumber() & 63)));

        if (m.getTimeStamp() == 0.0)   // e.g. auditioned notes: stamp them "now"
            m.setTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001);
        collector.addMessageToQueue(m);
    }

    // Level meter: the loudest sample of a track since the last call (message thread).
    float takePeak(int track) { return track >= 0 && track < maxTracks ? trackPeak[track].exchange(0.0f) : 0.0f; }

    std::atomic<float> masterVolume { 1.0f };
    float takeMasterPeak() { return masterPeak.exchange(0.0f); }

    void setSong(std::shared_ptr<const Song> s);

    // Insert effect slot of a track. Changing the type creates a new effect and swaps it in safely;
    // otherwise only the parameters are updated.
    void setEffect(int track, int slot, EffectType type, bool bypass, const float params[3]);
    // Hosted VST3 plugins. The sequencer takes ownership; the old instance is handed back/destroyed on the calling
    // (message) thread. Plugin windows and state access use the raw pointers below, also on the message thread only.
    void setInstrumentPlugin(int track, std::unique_ptr<juce::AudioPluginInstance> plugin);
    void setPluginEffect(int track, int slot, std::unique_ptr<juce::AudioPluginInstance> plugin, bool bypass);
    juce::AudioPluginInstance* getInstrumentPlugin(int track) const;
    juce::AudioPluginInstance* getEffectPlugin(int track, int slot) const;
    void setInstrument(int track, Instrument i)
    {
        if (instrument[track].exchange((int) i) != (int) i)
            releaseAll = true;
    }
    void setArmedTrack(int t)   // -1: no active track, live notes go nowhere
    {
        t = juce::jlimit(-1, maxTracks - 1, t);
        if (armedTrack.exchange(t) != t)
            releaseAll = true;   // keys still down belong to the old track; don't leave them hanging
    }

    void setSoloTrack(int t)   { soloTrackIdx = t; }   // >= 0: only this track plays (not while recording); -1: all
    void setPlaying(bool b)    { playing = b; }
    void setRecording(bool b)  { recording = b; }
    void setMetronome(bool b)  { metronome = b; }
    // Clips that play alone (track, clip index); empty = everything plays.
    void setSolo(std::vector<std::pair<int, int>> clips)
    {
        auto p = std::make_shared<const std::vector<std::pair<int, int>>>(std::move(clips));
        const juce::SpinLock::ScopedLockType sl(soloLock);
        soloSet = std::move(p);
    }
    void setClickStep(double beats) { clickStep = beats; }   // distance between clicks: 2, 1, 0.5 or 0.25 beats
    double getClickStep() const { return clickStep; }
    // Count-in: three clicks at endBeat-3, -2, -1 (always audible), then recording starts at endBeat. Pass a very negative value to cancel.
    void setCountInEnd(double endBeat) { countInEnd = endBeat; }
    bool isPlaying() const     { return playing; }
    bool isRecording() const   { return recording; }
    bool isMetronomeOn() const { return metronome; }

    double getPositionBeats() const;
    // Position for drawing: while playing it is advanced by the time since the last audio block, so the position line
    // moves evenly instead of in block-sized steps.
    double getSmoothPositionBeats() const;
    void setPositionBeats(double beats);
    double getSampleRate() const { return sampleRate; }
    void drainRecorded(std::vector<RecEvent>& dest);

    // --- juce::AudioSource (audio thread)
    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override {}
    void getNextAudioBlock(const juce::AudioSourceChannelInfo&) override;

private:
    void pushRecorded(juce::int64 samplePos, const juce::MidiMessage& m);
    double samplesPerBeat() const { return 60.0 / bpm.load() * sampleRate.load(); }

    juce::MidiMessageCollector collector;
    std::atomic<float> heldVelocity[128] {};   // velocity of the last note-on per key
    std::atomic<juce::uint64> held[2] { 0, 0 };   // live keys currently down (bit per MIDI note)

    std::atomic<bool> playing { false }, recording { false }, metronome { true };
    std::atomic<double> countInEnd { -1.0e9 };
    std::atomic<float> trackPeak[maxTracks] {};
    std::atomic<float> masterPeak { 0.0f };
    std::atomic<bool> songChanged { false };   // edits during playback: release sounding notes so none get stuck
    std::atomic<int> armedTrack { 0 };
    std::atomic<bool> releaseAll { false };
    std::atomic<int> instrument[maxTracks] {};   // Instrument per track
    std::atomic<juce::int64> blockPos { 0 };       // position at the start of the last audio block ...
    std::atomic<double> blockStampMs { 0.0 };      // ... and when that block was rendered (for getSmoothPositionBeats)
    std::atomic<juce::int64> position { 0 };   // transport position in samples; may be negative (count-in)
    std::atomic<double> sampleRate { 44100.0 }, bpm { 120.0 };

    juce::SpinLock songLock;
    std::shared_ptr<const Song> song;

    juce::SpinLock fxLock;                                  // guards swapping effect objects
    std::unique_ptr<Effect> effects[maxTracks][maxEffects];
    std::unique_ptr<juce::AudioPluginInstance> pluginInstr[maxTracks];   // VST3 instrument per track (guarded by fxLock)
    juce::AudioBuffer<float> pluginWork;                                 // audio thread: scratch for plugin instruments
    EffectType effectTypes[maxTracks][maxEffects] {};       // message thread only

    static constexpr int fifoSize = 4096;
    juce::AbstractFifo fifo { fifoSize };
    std::vector<RecEvent> fifoData = std::vector<RecEvent>(fifoSize);

    // audio-thread-only state
    juce::MidiBuffer trackMidi[maxTracks];

    // Per-track arpeggiator (audio thread only); the logic lives in engine/Arpeggiator.h.
    engine::Arpeggiator arp[maxTracks];
    std::vector<engine::MidiEvent> eventsIn, eventsOut, songEvents;   // scratch, reserved up front
    double freeClock = 0.0;                        // arp clock while the song is stopped
    std::vector<engine::MidiEvent> trackEvents, emptyEvents;   // the track's events for the voice engines (scratch)
    juce::AudioBuffer<float> scratch;
    bool wasPlaying = false;
    engine::StopFade stopFade;   // stop: short fade-out before everything is cut
    void killVoices();
    std::atomic<bool> jumped { false };
    std::atomic<double> clickStep { 1.0 };
    std::atomic<int> soloTrackIdx { -1 };
    juce::SpinLock soloLock;
    std::shared_ptr<const std::vector<std::pair<int, int>>> soloSet;
    engine::ClickGenerator click;
};
