// Fixed render scenarios straight through engine::Core (no JUCE). The same code is built natively (MSVC) and to WebAssembly (Emscripten):
// web/test_wasm_render.mjs compares the two renders sample by sample within a tolerance (libm / compiler differences are expected).
#pragma once
#include <array>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
#include "../engine/Core.h"

namespace corerender
{
    constexpr double sampleRate = 48000.0;
    constexpr int block = 128;

    struct Scenario { std::string name; std::shared_ptr<Song> song; int blocks = 600; bool metronome = false; };

    inline Clip clipWith(double start, double len, std::initializer_list<std::array<double, 4>> notes)   // start, length, pitch, velocity
    {
        Clip c; c.start = start; c.length = len;
        for (auto& n : notes) { Note x; x.start = n[0]; x.length = n[1]; x.pitch = (int) n[2]; x.velocity = (float) n[3]; c.notes.push_back(x); }
        return c;
    }

    inline std::vector<Scenario> scenarios()
    {
        std::vector<Scenario> out;
        const auto melody = [] { return clipWith(0, 4, { {0, 1, 48, 0.8}, {1, 1, 52, 0.6}, {2, 1, 55, 1.0}, {3, 0.5, 36, 0.7}, {2.5, 1.5, 60, 0.9} }); };
        for (int inst = 0; inst <= (int) lastInstrument; ++inst)   // every built-in instrument (VST needs a host)
        {
            if (inst == (int) Instrument::vst) continue;
            auto s = std::make_shared<Song>(); s->bpm = 120.0; s->tracks.resize(1);
            s->tracks[0].instrument = (Instrument) inst;
            s->tracks[0].clips.push_back(melody());
            out.push_back({ "instrument " + std::to_string(inst), s, 700 });
        }
        for (int fx : { (int) EffectType::delay, (int) EffectType::reverb, (int) EffectType::chorus, (int) EffectType::distortion, (int) EffectType::compressor })
        {
            auto s = std::make_shared<Song>(); s->bpm = 100.0; s->tracks.resize(1);
            s->tracks[0].clips.push_back(clipWith(0, 8, { {0, 3, 48, 0.9}, {0, 3, 55, 0.9}, {4, 0.5, 60, 1.0}, {5, 0.5, 64, 1.0}, {6, 1, 67, 1.0} }));
            EffectSlot e; e.type = (EffectType) fx; e.p[0] = 0.6f; e.p[1] = 0.4f; e.p[2] = 0.7f;
            s->tracks[0].effects.push_back(e);
            out.push_back({ "effect " + std::to_string(fx), s, 900 });
        }
        for (int pattern : { 0, 1, 2, 4, 5, 6, 7, 8, 9 })
        {
            auto s = std::make_shared<Song>(); s->bpm = 128.0; s->tracks.resize(1);
            auto& t = s->tracks[0];
            t.arp.on = true; t.arp.pattern = pattern; t.arp.rate = 2; t.arp.octaves = 2; t.arp.gate = 0.6f;
            t.clips.push_back(clipWith(0, 8, { {0, 3, 48, 0.8}, {0, 3, 52, 0.8}, {0, 3, 55, 0.8}, {4, 4, 50, 0.7}, {4, 4, 53, 0.7}, {4, 4, 57, 0.7} }));
            out.push_back({ "arp pattern " + std::to_string(pattern), s, 700 });
        }
        {   // several tracks: effects, volume line, pan, metronome
            auto s = std::make_shared<Song>(); s->bpm = 110.0; s->tracks.resize(4);
            s->tracks[0].instrument = Instrument::synth; s->tracks[1].instrument = Instrument::drums;
            s->tracks[2].instrument = Instrument::piano; s->tracks[3].instrument = Instrument::reeseBass;
            s->tracks[0].clips.push_back(clipWith(0, 8, { {0, 2, 60, 0.8}, {2, 2, 64, 0.8}, {4, 2, 67, 0.8}, {6, 2, 72, 0.8} }));
            s->tracks[1].clips.push_back(clipWith(0, 8, { {0, 0.25, 36, 1.0}, {1, 0.25, 38, 0.9}, {2, 0.25, 36, 1.0}, {3, 0.25, 38, 0.9}, {3.5, 0.25, 42, 0.5} }));
            s->tracks[2].clips.push_back(clipWith(2, 6, { {0, 1, 55, 0.7}, {1, 1, 59, 0.7}, {2, 2, 62, 0.7} }));
            s->tracks[3].clips.push_back(clipWith(0, 8, { {0, 1, 36, 0.9}, {2, 1, 43, 0.9}, {4, 1, 38, 0.9}, {6, 1, 45, 0.9} }));
            s->tracks[0].volumeAuto = { { 0.0, 0.2f }, { 4.0, 1.0f }, { 8.0, 0.4f } };
            for (int t = 0; t < 4; ++t) { s->tracks[(size_t) t].volume = 0.7f; s->tracks[(size_t) t].pan = ((float) t - 1.5f) * 0.4f; }
            EffectSlot d; d.type = EffectType::delay; d.p[0] = 0.4f; d.p[1] = 0.5f; d.p[2] = 0.6f;
            EffectSlot r; r.type = EffectType::reverb; r.p[0] = 0.5f; r.p[1] = 0.5f; r.p[2] = 0.5f;
            s->tracks[0].effects = { d }; s->tracks[2].effects = { r };
            out.push_back({ "multi-track + fx + auto", s, 1400, true });
        }
        {   // take lanes with their own sound / pan / ARP / effects and volume line, a clip with its own settings, muted notes and clips
            auto s = std::make_shared<Song>(); s->bpm = 118.0; s->tracks.resize(1);
            auto& t = s->tracks[0];
            t.instrument = Instrument::warmPad;
            Clip c0 = clipWith(0, 8, { {0, 2, 60, 0.8}, {2, 2, 64, 0.8}, {4, 2, 67, 0.8}, {6, 1, 72, 0.8} }); c0.lane = 0;
            Clip c1 = clipWith(0, 8, { {0, 1, 48, 0.9}, {1, 1, 52, 0.9}, {2, 1, 55, 0.9}, {3, 1, 59, 0.9} }); c1.lane = 1;
            Clip c2 = clipWith(8, 8, { {0, 2, 55, 0.8}, {2, 2, 59, 0.8}, {4, 2, 62, 0.8} }); c2.lane = 0;
            c2.over.ownSound = true; c2.over.cutoff = 0.25f; c2.over.resonance = 0.5f; c2.over.ownPan = true; c2.over.pan = 0.6f;
            Clip c3 = clipWith(8, 8, { {0, 1, 40, 0.9}, {1, 1, 43, 0.9}, {2, 1, 47, 0.9}, {3, 1, 50, 0.9} }); c3.lane = 1; c3.arp = true;
            c3.notes[1].muted = true;
            Clip c4 = clipWith(16, 4, { {0, 1, 70, 0.9} }); c4.lane = 0; c4.muted = true;
            t.clips = { c0, c1, c2, c3, c4 };
            t.laneSet.resize(2);
            t.laneSet[1].ownSound = true; t.laneSet[1].cutoff = 0.9f; t.laneSet[1].resonance = 0.3f; t.laneSet[1].ownPan = true; t.laneSet[1].pan = -0.5f;
            t.laneSet[1].ownArp = true; t.laneSet[1].arp.on = true; t.laneSet[1].arp.pattern = 2; t.laneSet[1].arp.rate = 1; t.laneSet[1].arp.octaves = 2;
            t.laneSet[1].ownFx = true;
            { EffectSlot e; e.type = EffectType::delay; e.p[0] = 0.3f; e.p[1] = 0.4f; e.p[2] = 0.5f; t.laneSet[1].effects.push_back(e); }
            t.laneAuto.resize(2); t.laneAuto[1] = { { 0.0, 1.0f }, { 8.0, 0.2f }, { 16.0, 1.0f } };
            out.push_back({ "lanes + clip settings + mute", s, 1700 });
        }
        return out;
    }

    // Renders one scenario; interleaved stereo.
    inline std::vector<float> render(const Scenario& sc)
    {
        const auto owned = std::make_unique<engine::Core>();   // (too big for the wasm stack)
        engine::Core& core = *owned;
        core.prepare(sampleRate);
        core.applySettings(*sc.song);
        core.setSong(sc.song);
        core.setMetronome(sc.metronome);
        core.setPlaying(true);
        std::vector<float> l((size_t) block), r((size_t) block), out;
        std::vector<engine::MidiEvent> none;
        out.reserve((size_t) sc.blocks * block * 2);
        for (int b = 0; b < sc.blocks; ++b)
        {
            float* ch[2] = { l.data(), r.data() };
            core.render(ch, 2, block, none, nullptr);
            for (int i = 0; i < block; ++i) { out.push_back(l[(size_t) i]); out.push_back(r[(size_t) i]); }
        }
        return out;
    }
}
