// Renders fixed scenarios through the real Sequencer (offline, no audio device) and prints a hash of each output.
#include <array>
// Run before and after a refactoring of the engine: the hashes must not change.
#include "Sequencer.h"
#include <cstdio>
#include <cstring>
#include <cstdint>

static uint64_t fnv(uint64_t h, const float* data, int n)
{
    for (int i = 0; i < n; ++i)
    {
        uint32_t bits; std::memcpy(&bits, &data[i], 4);
        h ^= bits; h *= 1099511628211ull;
    }
    return h;
}

static Clip clipWith(double start, double len, std::initializer_list<std::array<double, 4>> notes)   // start, length, pitch, velocity
{
    Clip c; c.start = start; c.length = len;
    for (auto& n : notes) { Note x; x.start = n[0]; x.length = n[1]; x.pitch = (int) n[2]; x.velocity = (float) n[3]; c.notes.push_back(x); }
    return c;
}

struct Result { uint64_t hash = 14695981039346656037ull; float peak = 0.0f; };

// Plays `blocks` blocks of `blockSize` samples. The hook runs before each block (block index) to poke the sequencer.
template <typename Hook>
static Result run(Sequencer& seq, int blocks, int blockSize, Hook hook)
{
    Result r;
    juce::AudioBuffer<float> buf(2, blockSize);
    for (int b = 0; b < blocks; ++b)
    {
        hook(b);
        buf.clear();
        juce::AudioSourceChannelInfo info(&buf, 0, blockSize);
        seq.getNextAudioBlock(info);
        for (int c = 0; c < 2; ++c)
        {
            r.hash = fnv(r.hash, buf.getReadPointer(c), blockSize);
            r.peak = juce::jmax(r.peak, buf.getMagnitude(c, 0, blockSize));
        }
    }
    return r;
}

static void report(const char* name, const Result& r) { std::printf("%-28s %016llx peak %.4f\n", name, (unsigned long long) r.hash, r.peak); }

int main()
{
    const double sr = 44100.0;
    const int bs = 441;   // odd-ish block size so events land mid-block

    // Scenario 1: every instrument, a short melody, metronome off.
    const int lastInstrument = (int) Instrument::crackle;
    for (int inst = 0; inst <= lastInstrument; ++inst)
    {
        if (inst == (int) Instrument::vst) continue;
        Sequencer seq; seq.prepareToPlay(bs, sr);
        auto song = std::make_shared<Song>();
        song->bpm = 120.0; song->tracks.resize(1);
        song->tracks[0].instrument = (Instrument) inst;
        song->tracks[0].clips.push_back(clipWith(0, 4, { {0, 1, 48, 0.8}, {1, 1, 52, 0.6}, {2, 1, 55, 1.0}, {3, 0.5, 36, 0.7}, {2.5, 1.5, 60, 0.9} }));
        seq.setSong(song); seq.setInstrument(0, (Instrument) inst); seq.setMetronome(false); seq.setPlaying(true);
        char name[48]; std::snprintf(name, sizeof name, "instrument %d", inst);
        report(name, run(seq, 400, bs, [](int) {}));
    }

    // Scenario 1b: more simultaneous notes than voices (voice stealing), with custom envelope and parameter changes.
    for (int inst : { (int) Instrument::synth, (int) Instrument::piano, (int) Instrument::bass, (int) Instrument::drums })
    {
        Sequencer seq; seq.prepareToPlay(bs, sr);
        auto song = std::make_shared<Song>(); song->bpm = 120.0; song->tracks.resize(1);
        song->tracks[0].instrument = (Instrument) inst;
        Clip c; c.start = 0; c.length = 8;
        for (int i = 0; i < 24; ++i) { Note x; x.start = 0.25 * i; x.length = 3.0 + (i % 3); x.pitch = 36 + (i * 5) % 40; x.velocity = 0.5f + 0.02f * i; c.notes.push_back(x); }
        song->tracks[0].clips.push_back(c);
        seq.setSong(song); seq.setInstrument(0, (Instrument) inst); seq.setMetronome(false); seq.setPlaying(true);
        char name[48]; std::snprintf(name, sizeof name, "overload %d", inst);
        report(name, run(seq, 600, bs, [&](int b)
        {
            if (b == 100) { seq.synths[0].params.cutoff = 0.3f; seq.synths[0].params.resonance = 0.8f; }
            if (b == 200) { seq.synths[0].params.envCustom = true; seq.synths[0].params.envA = 0.05f; seq.synths[0].params.envR = 0.6f; }
        }));
    }

    // Scenario 1c: each effect on its own (synth chord), all three parameter positions.
    for (int fxType : { (int) EffectType::delay, (int) EffectType::reverb, (int) EffectType::chorus, (int) EffectType::distortion, (int) EffectType::compressor })
        for (float v : { 0.1f, 0.9f })
        {
            Sequencer seq; seq.prepareToPlay(bs, sr);
            auto song = std::make_shared<Song>(); song->bpm = 100.0; song->tracks.resize(1);
            song->tracks[0].instrument = Instrument::synth;
            song->tracks[0].clips.push_back(clipWith(0, 8, { {0, 3, 48, 0.9}, {0, 3, 55, 0.9}, {4, 0.5, 60, 1.0}, {5, 0.5, 64, 1.0}, {6, 1, 67, 1.0} }));
            const float fx[3] = { v, 1.0f - v, 0.7f };
            seq.setEffect(0, 0, (EffectType) fxType, false, fx);
            seq.setSong(song); seq.setInstrument(0, Instrument::synth); seq.setMetronome(false); seq.setPlaying(true);
            char name[48]; std::snprintf(name, sizeof name, "effect %d v=%.1f", fxType, v);
            report(name, run(seq, 500, bs, [](int) {}));
        }

    // Scenario 2: metronome at all speeds, plus a count-in.
    for (double step : { 1.0, 2.0, 0.5, 0.25 })
    {
        Sequencer seq; seq.prepareToPlay(bs, sr);
        auto song = std::make_shared<Song>(); song->bpm = 97.0;
        seq.setSong(song); seq.setMetronome(true); seq.setClickStep(step); seq.setPlaying(true);
        char name[48]; std::snprintf(name, sizeof name, "metronome step %.2f", step);
        report(name, run(seq, 300, bs, [](int) {}));
    }
    {
        Sequencer seq; seq.prepareToPlay(bs, sr);
        auto song = std::make_shared<Song>(); song->bpm = 120.0;
        seq.setSong(song); seq.setMetronome(false); seq.setPositionBeats(-3.0); seq.setCountInEnd(0.0); seq.setPlaying(true);
        report("count-in", run(seq, 200, bs, [](int) {}));
    }

    // Scenario 3: arpeggiator, every deterministic pattern, a held chord from a clip.
    for (int pattern : { 0, 1, 2, 4, 5, 6, 7, 8, 9 })
    {
        Sequencer seq; seq.prepareToPlay(bs, sr);
        auto song = std::make_shared<Song>(); song->bpm = 128.0; song->tracks.resize(1);
        song->tracks[0].instrument = Instrument::synth;
        song->tracks[0].arp.on = true; song->tracks[0].arp.pattern = pattern; song->tracks[0].arp.rate = 2; song->tracks[0].arp.octaves = 2; song->tracks[0].arp.gate = 0.6f;
        song->tracks[0].clips.push_back(clipWith(0, 8, { {0, 3, 48, 0.8}, {0, 3, 52, 0.8}, {0, 3, 55, 0.8}, {4, 4, 50, 0.7}, {4, 4, 53, 0.7}, {4, 4, 57, 0.7} }));
        seq.setSong(song); seq.setInstrument(0, Instrument::synth); seq.setMetronome(false); seq.setPlaying(true);
        char name[48]; std::snprintf(name, sizeof name, "arp pattern %d", pattern);
        report(name, run(seq, 500, bs, [](int) {}));
    }

    // Scenario 4: several tracks with effects, volume automation, mute, solo of clips and of a track, jump and stop (fade).
    {
        Sequencer seq; seq.prepareToPlay(bs, sr);
        auto song = std::make_shared<Song>(); song->bpm = 110.0; song->tracks.resize(4);
        song->tracks[0].instrument = Instrument::synth;
        song->tracks[1].instrument = Instrument::drums;
        song->tracks[2].instrument = Instrument::piano;
        song->tracks[3].instrument = Instrument::bass;
        song->tracks[0].clips.push_back(clipWith(0, 8, { {0, 2, 60, 0.8}, {2, 2, 64, 0.8}, {4, 2, 67, 0.8}, {6, 2, 72, 0.8} }));
        song->tracks[1].clips.push_back(clipWith(0, 8, { {0, 0.25, 36, 1.0}, {1, 0.25, 38, 0.9}, {2, 0.25, 36, 1.0}, {3, 0.25, 38, 0.9}, {3.5, 0.25, 42, 0.5}, {4, 0.25, 36, 1.0}, {5, 0.25, 38, 1.0} }));
        song->tracks[2].clips.push_back(clipWith(2, 6, { {0, 1, 55, 0.7}, {1, 1, 59, 0.7}, {2, 2, 62, 0.7} }));
        song->tracks[3].clips.push_back(clipWith(0, 4, { {0, 1, 36, 0.9}, {2, 1, 43, 0.9} }));
        song->tracks[3].clips.push_back(clipWith(4, 4, { {0, 1, 38, 0.9}, {2, 1, 45, 0.9} }));
        song->tracks[0].volumeAuto = { {0.0, 0.2f}, {4.0, 1.0f}, {8.0, 0.4f} };
        for (int t = 0; t < 4; ++t) { seq.synths[t].params.volume = 0.7f; seq.synths[t].params.pan = (t - 1.5f) * 0.4f; }
        seq.synths[1].params.mute = true;
        const float fx[3] = { 0.4f, 0.5f, 0.6f };
        seq.setEffect(0, 0, EffectType::delay, false, fx);
        seq.setEffect(0, 1, EffectType::chorus, false, fx);
        seq.setEffect(2, 0, EffectType::reverb, false, fx);
        seq.setEffect(3, 0, EffectType::distortion, false, fx);
        seq.setEffect(3, 1, EffectType::compressor, false, fx);
        for (int t = 0; t < 4; ++t) seq.setInstrument(t, song->tracks[(size_t) t].instrument);
        seq.setSong(song); seq.setMetronome(true); seq.setClickStep(1.0); seq.setPlaying(true);
        report("multi-track + fx + auto", run(seq, 700, bs, [&](int b)
        {
            if (b == 150) seq.setSolo({ {0, 0}, {3, 1} });                   // clips play alone
            if (b == 260) seq.setSolo({});
            if (b == 300) seq.setSoloTrack(2);                               // a track plays alone
            if (b == 380) seq.setSoloTrack(-1);
            if (b == 420) seq.setPositionBeats(1.5);                         // jump
            if (b == 520) seq.setPlaying(false);                             // stop: fade out
            if (b == 600) seq.setPlaying(true);
            if (b == 650) { auto s2 = std::make_shared<Song>(*song); s2->bpm = 140.0; seq.setSong(s2); }   // edit during playback
        }));
    }
    return 0;
}
