// C API of the web engine: engine::Core + LiveQueue + SongSnapshot behind plain functions, no JS glue.
// Used by web/host/worklet.js (AudioWorklet) and web/host/engine-client.mjs. All calls happen on the audio thread.
#include <cstdint>
#include <memory>
#include <vector>
#include "../../engine/Core.h"
#include "../../engine/DrumKit.h"
#include "../../engine/LiveQueue.h"
#include "../../engine/SongSnapshot.h"

namespace
{
    engine::Core* core = nullptr;
    engine::LiveQueue queue;
    std::vector<float> left, right;
    std::vector<engine::MidiEvent> live;
    std::vector<std::pair<int, int>> soloClips;
    std::vector<engine::RecEvent> recorded;
    double sr = 48000.0;
    float arpOut[16 * 128];
}

extern "C"
{
    void host_init(int sampleRate)
    {
        sr = (double) sampleRate;
        core = new engine::Core();
        core->prepare(sr);
        left.assign(4096, 0.0f); right.assign(4096, 0.0f);
        live.reserve(256); recorded.reserve(512);
        core->setMetronome(false);
    }

    float* host_left()  { return left.data(); }
    float* host_right() { return right.data(); }

    // Renders n samples (n <= 4096) of the block that starts at `blockStart` seconds on the audio clock.
    void host_render(int n, double blockStart)
    {
        queue.take(blockStart, n, sr, live);
        float* ch[2] = { left.data(), right.data() };
        core->render(ch, 2, n, live, nullptr);
    }

    // --- song
    // keep_voices: only the sound changed, so what is sounding plays on. Returns the number of tracks, or -1 if the data is invalid.
    int host_load_snapshot(const double* data, int count, int keep_voices)
    {
        auto song = std::make_shared<Song>();
        if (!engine::snapshot::read(data, (size_t) count, *song)) return -1;
        core->applySettings(*song);
        core->setSong(song, keep_voices != 0);
        return (int) song->tracks.size();
    }

    // --- transport
    void host_set_playing(int on)       { core->setPlaying(on != 0); }
    void host_set_recording(int on)     { core->setRecording(on != 0); }
    void host_set_song_silent(int on)   { core->setSongSilent(on != 0); }   // while recording, the song itself is not played
    void host_set_metronome(int on)     { core->setMetronome(on != 0); }
    void host_set_click_step(double b)  { core->setClickStep(b); }
    void host_set_count_in_end(double b){ core->setCountInEnd(b); }
    void host_set_position(double beats){ core->setPositionBeats(beats); }
    // What a drum pad sounds like (engine/DrumKit.h); base -1: the pad's own drum. One kit for the whole app.
    void host_set_drum(int pad, int base, float tune, float length, float bright, float click, float level)
    {
        if (pad >= 0 && pad < drumPads) drumkit::set(pad, { base, tune, length, bright, click, level });
    }
    void host_set_master(float v)       { core->masterVolume = v; }
    void host_set_armed(int track)      { core->setArmedTrack(track); }
    void host_set_solo_track(int track) { core->setSoloTrack(track); }
    void host_panic()                   { core->requestRelease(); }
    void host_set_loop(int on, double start, double end) { core->setLoop(on != 0, start, end); }
    int host_loop_passes()              { return core->getLoopPasses(); }   // wraps since recording began

    // Clips that play alone: clear, add (track, clip) pairs, then commit.
    void host_solo_clear()              { soloClips.clear(); }
    void host_solo_add(int track, int clip) { soloClips.emplace_back(track, clip); }
    void host_solo_commit()             { core->setSolo(soloClips); }

    // --- live MIDI: `at` in seconds on the audio clock (event time), a latency is added by the queue
    // `tone`: a drum hit with settings of its own (see packDrumTone), 0: as its pad sounds.
    void host_midi(double at, int status, int d1, int d2, double tone)
    {
        const engine::MidiEvent e { 0, (std::uint8_t) status, (std::uint8_t) d1, (std::uint8_t) d2, (std::uint64_t) tone };
        core->trackKey(e);
        queue.push(at, e);
    }
    void host_set_midi_latency(double seconds) { queue.setLatency(seconds); }

    // --- read back
    double host_position()           { return core->getSmoothPositionBeats(); }
    float host_track_peak(int track) { return core->takePeak(track); }
    float host_master_peak()         { return core->takeMasterPeak(); }
    int host_is_note_held(int note)  { return core->isNoteHeld(note) ? 1 : 0; }

    // How brightly to light the held notes the arpeggiators play, `secondsAgo` (the audio output delay) before now:
    // 16 tracks x 128 pitches, each 0..1.
    float* host_arp_levels(double secondsAgo)
    {
        for (int t = 0; t < 16; ++t)
            core->arpLevels(t, secondsAgo, arpOut + t * 128);
        return arpOut;
    }

    // Recorded notes since the last call: writes 4 doubles per event (samplePos, status, d1, d2) to `out`; returns the count.
    int host_take_recorded(double* out, int capacityEvents)
    {
        recorded.clear();
        core->drainRecorded(recorded);
        const int n = std::min((int) recorded.size(), capacityEvents);
        for (int i = 0; i < n; ++i)
        {
            out[4 * i] = (double) recorded[(size_t) i].samplePos;
            out[4 * i + 1] = recorded[(size_t) i].data[0];
            out[4 * i + 2] = recorded[(size_t) i].data[1];
            out[4 * i + 3] = recorded[(size_t) i].data[2];
        }
        return n;
    }
}
