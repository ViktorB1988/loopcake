#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>
#include "Arpeggiator.h"
#include "DrumEngine.h"
#include "Effects.h"
#include "Metronome.h"
#include "Mix.h"
#include "PianoEngine.h"
#include "Scheduler.h"
#include "SpinLock.h"
#include "SynthEngine.h"
#include "ToneEngine.h"
#include "Song.h"

// The sequencer core: transport, song playback, metronome, live notes, recording capture, arpeggiators,
// per-track voice engines, insert effects, mixing. It has no framework dependency; a host (the JUCE
// adapter on the desktop, an AudioWorklet in the browser) feeds it blocks and live MIDI.
namespace engine
{
    // One recorded MIDI note event, stamped with its position in samples on the transport.
    struct RecEvent
    {
        std::int64_t samplePos = 0;
        std::uint8_t data[3] {};
    };

    // Lets the host render a hosted instrument (VST3 on the desktop) into a track.
    class InstrumentHost
    {
    public:
        virtual ~InstrumentHost() = default;
        // Mix the instrument of `track` into `audio`. `events` are the track's notes for this block;
        // `allOff`: send all-notes-off / all-sound-off first.
        virtual void renderInstrument(int track, AudioView& audio, const std::vector<MidiEvent>& events, bool allOff) = 0;
    };

    class Core
    {
    public:
        Core();

        SynthEngine synths[maxTracks];
        DrumEngine drums[maxTracks];   // each track plays through one of the engines,
        PianoEngine pianos[maxTracks]; // chosen by setInstrument
        ToneEngine tones[maxTracks];   // bass, organ, pluck, strings, bell, lead ...

        // A take lane with its own volume line is mixed on its own: it has its own set of engines (created on the control side).
        static constexpr int maxLaneSets = maxSlots;   // 16 lanes + 16 clips with sound settings of their own (see slotCfg)
        struct LaneSet
        {
            SynthEngine synth;
            DrumEngine drum;
            PianoEngine piano;
            ToneEngine tone;
            std::vector<MidiEvent> events;
            Arpeggiator arp;   // the lane's own arpeggiator
            std::unique_ptr<Effect> fx[maxEffects];   // own insert effects (when the lane overrides the track's)
            EffectType fxType[maxEffects] {};          // message thread only
            std::int64_t idle = 0;   // samples since it last had a line to follow (tails still ring for a while)
            float lastVolume = -1.0f;   // lane fader in the last block (for a click-free ramp)
            LaneSet() { drum.setParams(&synth.params); piano.setParams(&synth.params); tone.setParams(&synth.params); }
        };

        float levelNow[maxTracks] = {}, panNow[maxTracks] = {}, masterNow = 0.0f;   // faders as last rendered (see glide)
        bool fadersKnown[maxTracks] = {}, masterKnown = false;
        unsigned prevLaneMask[maxTracks] = {};   // which lanes had engines of their own in the last block
        SpinLock eqLock;                     // guards eqSet
        Eq eqSet[maxTracks], eqNow[maxTracks];   // as last applied; as the audio thread uses them
        TrackEqProcessor eqFx[maxTracks];
        SpinLock fxLock;   // guards swapping effect objects and hosted instruments

        // --- control side (message thread)
        float lastVelocity(int pitch) const { return heldVelocity[pitch & 127].load(); }
        bool isNoteHeld(int pitch) const { return (held[pitch >> 6].load() >> (pitch & 63)) & 1u; }
        void trackKey(const MidiEvent& e);   // keeps lastVelocity / isNoteHeld up to date for live notes

        float takePeak(int track) { return track >= 0 && track < maxTracks ? trackPeak[track].exchange(0.0f) : 0.0f; }   // loudest sample since the last call
        std::atomic<float> masterVolume { 1.0f };
        float takeMasterPeak() { return masterPeak.exchange(0.0f); }

        void setSong(std::shared_ptr<const Song> s, bool keepVoices = false);
        // Applies the song's per-track settings (levels, pan, mute, tone, envelope, instrument, master volume and the built-in
        // insert effects) as the desktop's syncEngines does. Hosted plugins (VST) are not touched.
        void applySettings(const Song& s);        // = applyTrackSettings + applyEffects
        void applyTrackSettings(const Song& s);   // per-track sound settings, instrument and master volume
        void applyLaneEffects(const Song& s);     // the own effects of take lanes
        void applyEffects(const Song& s);         // built-in insert effects (hosted plugins are left alone); also the lanes' own ones
        void setEffect(int track, int slot, EffectType type, bool bypass, const float params[3]);
        std::unique_ptr<Effect> takeEffect(int track, int slot);   // removes the effect and hands it over
        void installEffect(int track, int slot, std::unique_ptr<Effect> fresh, EffectType type);   // e.g. a hosted plugin
        Effect* effectAt(int track, int slot) const;

        void setInstrument(int track, Instrument i)
        {
            if (instrument[track].exchange((int) i) != (int) i)
                releaseTracks |= 1u << track;   // only this track's sounding notes are released (the others keep playing)
        }
        void setArmedTrack(int t)   // -1: no active track, live notes go nowhere
        {
            t = std::max(-1, std::min(maxTracks - 1, t));
            const int old = armedTrack.exchange(t);
            if (old != t)
                if (old >= 0)
                    releaseTracks |= 1u << old;   // keys still down belong to the old track; don't leave them hanging
        }
        void requestRelease() { releaseAll = true; }
        std::atomic<unsigned> releaseTracks { 0 };   // bit n: release the sounding notes of track n only

        void setSoloLanes(const unsigned* masks)   // per track: bit n = take lane n is soloed (like soloed tracks)
        {
            bool changed = false;
            for (int t = 0; t < maxTracks; ++t)
                changed = (soloLaneBits[t].exchange(masks[t]) != masks[t]) || changed;
            if (changed) jumped = true;
        }
        void setSoloMask(unsigned m) { if (soloMaskBits.exchange(m) != m) jumped = true; }   // (a change restarts what sounds, so no note-off is lost)   // bit n: track n is soloed (0 = none); only those tracks play
        void setSongSilent(bool b) { songSilent = b; }   // recording only: the song itself is not played (only the metronome and live notes)
        void setSoloTrack(int t)   { soloTrackIdx = t; }   // >= 0: only this track plays (not while recording); -1: all
        void setPlaying(bool b)    { playing = b; }
        void setRecording(bool b)  { recording = b; }
        void setMetronome(bool b)  { metronome = b; }
        void setSolo(std::vector<std::pair<int, int>> clips);   // clips that play alone (track, clip); empty = everything plays
        void setClickStep(double beats) { clickStep = beats; }   // distance between clicks: 2, 1, 0.5 or 0.25 beats
        double getClickStep() const { return clickStep; }
        // Count-in: three clicks at endBeat-3, -2, -1 (always audible), then recording starts at endBeat. Pass a very negative value to cancel.
        void setCountInEnd(double endBeat) { countInEnd = endBeat; }
        // Loop playback: when the position reaches endBeat it jumps back to startBeat, sample-accurately (also while recording).
        // While recording, recorded events carry a "virtual" position that keeps counting up over the passes (see getLoopPasses).
        void setLoop(bool on, double startBeat, double endBeat) { loopStartBeat = startBeat; loopEndBeat = endBeat; loopOn = on; }
        int getLoopPasses() const { return loopPasses; }   // how many times the loop has wrapped since recording began
        bool isPlaying() const     { return playing; }
        bool isRecording() const   { return recording; }
        bool isMetronomeOn() const { return metronome; }

        double getPositionBeats() const;
        double getSmoothPositionBeats() const;   // advanced by the time since the last block, for an even position line
        // How brightly to light the held note `pitch`: 1 while an arpeggiator of this track plays it, then fading out over
        // arpFadeSeconds. `secondsAgo`: the audio output delay.
        static constexpr double arpFadeSeconds = 0.04;
        float arpLevel(int track, int pitch, double secondsAgo) const;
        void arpLevels(int track, double secondsAgo, float* out) const;   // all 128 pitches at once (the web app)
        void setPositionBeats(double beats);
        double getSampleRate() const { return sampleRate; }
        void drainRecorded(std::vector<RecEvent>& dest);

        // --- audio side
        void prepare(double sampleRate);
        // Renders `n` samples into `out` (planar, `numChannels` channels); `live` are the live MIDI events of the block.
        void render(float* const* out, int numChannels, int n, const std::vector<MidiEvent>& live, InstrumentHost* host);

    private:
        void renderBlock(float* const* out, int numChannels, int n, const std::vector<MidiEvent>& live, InstrumentHost* host);
        std::atomic<bool> loopOn { false };
        std::atomic<double> loopStartBeat { 0.0 }, loopEndBeat { 0.0 };
        std::atomic<int> loopPasses { 0 };
        std::int64_t recordOffset = 0;   // audio thread: samples added to recorded positions after each loop wrap
        std::vector<MidiEvent> liveFirst, liveSecond;
        void pushRecorded(std::int64_t samplePos, const MidiEvent& e);
        double samplesPerBeat() const { return 60.0 / bpm.load() * sampleRate.load(); }
        void killVoices();
        static double nowMs();

        std::atomic<float> heldVelocity[128] {};
        std::atomic<std::uint64_t> held[2] { 0, 0 };

        std::atomic<bool> playing { false }, recording { false }, metronome { true };
        std::atomic<double> countInEnd { -1.0e9 };
        std::atomic<float> trackPeak[maxTracks] {};
        std::atomic<float> masterPeak { 0.0f };
        std::atomic<bool> songChanged { false };   // edits during playback: release sounding notes so none get stuck
        std::atomic<int> armedTrack { 0 };
        std::atomic<bool> releaseAll { false };
        std::atomic<int> instrument[maxTracks] {};
        std::atomic<std::int64_t> blockPos { 0 };   // position at the start of the last audio block ...
        std::atomic<double> blockStampMs { 0.0 };   // ... and when that block was rendered
        std::atomic<std::int64_t> blockFrames { 0 };   // stream time of the last block (never jumps, unlike the position)
        std::int64_t frames = 0;                       // audio thread: stream time of the next block
        ArpLog arpLog[maxTracks];
        std::atomic<std::int64_t> position { 0 };   // transport position in samples; may be negative (count-in)
        std::atomic<double> sampleRate { 44100.0 }, bpm { 120.0 };

        SpinLock songLock;
        std::shared_ptr<const Song> song;

        std::unique_ptr<Effect> effects[maxTracks][maxEffects];
        EffectType effectTypes[maxTracks][maxEffects] {};   // message thread only

        // recorded notes: single-producer (audio) / single-consumer (message) ring buffer
        static constexpr int fifoSize = 4096;
        std::vector<RecEvent> fifoData = std::vector<RecEvent>(fifoSize);
        std::atomic<int> fifoWrite { 0 }, fifoRead { 0 };

        // audio-thread-only state
        std::vector<MidiEvent> trackEvents[maxTracks];   // each track's notes for the current block
        Arpeggiator arp[maxTracks];
        std::vector<MidiEvent> eventsOut, songEvents, noEvents, laneArpOut, arpIn, arpRest;
        double freeClock = 0.0;   // arp clock while the song is stopped
        std::vector<float> scratch[AudioView::maxChannels];
        std::vector<float> laneScratch[AudioView::maxChannels];
        std::vector<float> postFx[AudioView::maxChannels];   // lanes with their own effects, added after the track's effects
        std::atomic<LaneSet*> laneSets[maxTracks][maxLaneSets] = {};
        std::unique_ptr<LaneSet> laneSetStore[maxTracks][maxLaneSets];
        void ensureLaneSets(const Song& s);
        template <typename F> void eachLaneSet(F f) { for (auto& row : laneSets) for (auto& a : row) if (auto* ls = a.load()) f(*ls); }
        bool wasPlaying = false;
        StopFade stopFade;
        ClickGenerator click;
        std::atomic<bool> jumped { false };
        std::atomic<double> clickStep { 1.0 };
        std::atomic<int> soloTrackIdx { -1 };
        std::atomic<bool> songSilent { false };
        std::atomic<unsigned> soloMaskBits { 0 };
        std::atomic<unsigned> soloLaneBits[maxTracks] = {};
        SpinLock soloLock;
        std::shared_ptr<const std::vector<std::pair<int, int>>> soloSet;
    };
}
