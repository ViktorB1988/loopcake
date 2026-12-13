// Spike: the real engine::Core compiled to WebAssembly with a tiny C API (no JS glue needed).
#include <cstdint>
#include <memory>
#include <vector>
#include "../../engine/Core.h"
#include "../../engine/SongSnapshot.h"

namespace
{
    engine::Core* core = nullptr;
    std::vector<float> outL, outR;
    std::vector<engine::MidiEvent> live;

    Clip clipOf(double start, double len, std::initializer_list<std::array<double, 4>> notes)
    {
        Clip c; c.start = start; c.length = len;
        for (auto& n : notes) { Note x; x.start = n[0]; x.length = n[1]; x.pitch = (int) n[2]; x.velocity = (float) n[3]; c.notes.push_back(x); }
        return c;
    }
}

extern "C"
{
    engine::Core* spike_core_ptr() { return core; }

    void spike_init(int sampleRate)
    {
        core = new engine::Core();
        core->prepare((double) sampleRate);
        outL.assign(4096, 0.0f); outR.assign(4096, 0.0f);
        live.reserve(64);
        core->setMetronome(false);
    }

    float* spike_left()  { return outL.data(); }
    float* spike_right() { return outR.data(); }

    // Renders n samples into spike_left()/spike_right().
    void spike_render(int n)
    {
        float* ch[2] = { outL.data(), outR.data() };
        core->render(ch, 2, n, live, nullptr);
        live.clear();
    }

    // Live note for the armed track (track 0), arriving "now" at the start of the next block.
    void spike_note(int on, int note, int velocity)
    {
        live.push_back(on ? engine::MidiEvent::noteOn(1, note, velocity, 0) : engine::MidiEvent::noteOff(1, note, 0));
        core->trackKey(live.back());
    }

    // Song snapshot (engine/SongSnapshot.h): returns the number of tracks, or -1 if the data is invalid.
    int spike_load_snapshot(const double* data, int count)
    {
        auto song = std::make_shared<Song>();
        if (!engine::snapshot::read(data, (size_t) count, *song)) return -1;
        core->applySettings(*song);
        core->setSong(song);
        return (int) song->tracks.size();
    }

    // Test helper: reads a snapshot and writes it out again; returns the number of doubles (or -1).
    int spike_snapshot_roundtrip(const double* in, int count, double* out, int capacity)
    {
        Song song;
        if (!engine::snapshot::read(in, (size_t) count, song)) return -1;
        std::vector<double> v;
        engine::snapshot::write(song, v);
        for (size_t i = 0; i < v.size() && (int) i < capacity; ++i) out[i] = v[i];
        return (int) v.size();
    }

    void spike_instrument(int track, int instrument) { core->setInstrument(track, (Instrument) instrument); }
    void spike_play(int on) { core->setPlaying(on != 0); }
    float spike_master_peak() { return core->takeMasterPeak(); }
    double spike_position() { return core->getSmoothPositionBeats(); }

    // A four-track demo song: synth chords, drums, bass and piano, with delay + reverb on the synth.
    void spike_demo()
    {
        auto song = std::make_shared<Song>();
        song->bpm = 110.0;
        song->tracks.resize(4);
        song->tracks[0].instrument = Instrument::synth;
        song->tracks[1].instrument = Instrument::drums;
        song->tracks[2].instrument = Instrument::bass;
        song->tracks[3].instrument = Instrument::piano;
        for (int bar = 0; bar < 8; ++bar)
        {
            const double s = bar * 4.0;
            const int root = (bar % 2 == 0) ? 57 : 53;
            song->tracks[0].clips.push_back(clipOf(s, 4, { {0, 3.5, (double) root, 0.7}, {0, 3.5, (double) root + 3, 0.7}, {0, 3.5, (double) root + 7, 0.7} }));
            song->tracks[1].clips.push_back(clipOf(s, 4, { {0, 0.25, 36, 1.0}, {1, 0.25, 38, 0.9}, {2, 0.25, 36, 1.0}, {3, 0.25, 38, 0.9},
                                                           {0.5, 0.25, 42, 0.5}, {1.5, 0.25, 42, 0.5}, {2.5, 0.25, 42, 0.5}, {3.5, 0.25, 42, 0.5} }));
            song->tracks[2].clips.push_back(clipOf(s, 4, { {0, 1, (double) root - 24, 0.9}, {2, 1, (double) root - 24, 0.9}, {3, 0.5, (double) root - 17, 0.8} }));
            song->tracks[3].clips.push_back(clipOf(s, 4, { {0.5, 0.5, (double) root + 12, 0.6}, {1.5, 0.5, (double) root + 15, 0.6}, {2.5, 1, (double) root + 19, 0.6} }));
        }
        core->setSong(song);
        for (int t = 0; t < 4; ++t) core->setInstrument(t, song->tracks[(size_t) t].instrument);
        const float fx[3] = { 0.5f, 0.45f, 0.35f };
        core->setEffect(0, 0, EffectType::delay, false, fx);
        core->setEffect(0, 1, EffectType::reverb, false, fx);
        core->setPositionBeats(0.0);
    }
}
