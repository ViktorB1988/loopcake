// Desktop reference for the web port's file handling:
//   SnapshotDump gen  <out.dawproj>          writes a project that uses every feature (through ProjectFile::toJson)
//   SnapshotDump dump <in.dawproj> <out.bin> loads a project with the real loader and writes its engine snapshot (raw doubles)
// web/test_snapshot.mjs compares the dump with what the TypeScript side produces from the same file.
#include <cstdio>
#include <fstream>
#include <sstream>
#include "ProjectFile.h"
#include "../engine/SongSnapshot.h"

static Song featureSong()
{
    Song s;
    s.bpm = 97.5; s.masterVolume = 0.85f;
    s.tracks.clear();
    const Instrument inst[] = { Instrument::synth, Instrument::drums, Instrument::piano, Instrument::bass, Instrument::acidBass, Instrument::choirPad,
                                Instrument::musicBox, Instrument::crackle };
    for (int t = 0; t < 8; ++t)
    {
        Track tr;
        tr.name = "Track " + std::to_string(t + 1);
        tr.instrument = inst[t];
        tr.cutoff = 0.1f + 0.1f * (float) t; tr.resonance = 0.05f * (float) t; tr.volume = 0.5f + 0.05f * (float) t; tr.pan = -0.7f + 0.2f * (float) t;
        tr.mute = (t == 3);
        if (t % 2 == 0) { tr.env.custom = true; tr.env.attack = 0.02f; tr.env.decay = 0.3f; tr.env.sustain = 0.6f; tr.env.release = 0.9f; }
        tr.arp.on = (t == 0 || t == 5); tr.arp.pattern = t % 10; tr.arp.rate = (t * 3) % 11; tr.arp.octaves = 1 + t % 3; tr.arp.gate = 0.3f + 0.05f * (float) t;
        const EffectType types[] = { EffectType::delay, EffectType::reverb, EffectType::chorus, EffectType::distortion };
        for (int k = 0; k < (t % 5); ++k)
        {
            EffectSlot e; e.type = types[k % 4]; e.bypass = (k == 1); e.p[0] = 0.1f * (float) (k + 1); e.p[1] = 0.9f - 0.1f * (float) k; e.p[2] = 0.33f;
            tr.effects.push_back(e);
        }
        if (t == 2) { EffectSlot e; e.type = EffectType::compressor; e.p[0] = 0.25f; e.p[1] = 0.5f; e.p[2] = 0.75f; tr.effects.push_back(e); }
        if (t == 1) { tr.volumeAuto = { { 0.0, 0.2f }, { 4.0, 1.0f }, { 8.5, 0.4f } }; }
        for (int c = 0; c < 3; ++c)
        {
            Clip cl; cl.start = c * 8.0 + t; cl.length = 4.0 + c; cl.patternLength = (c == 2) ? 2.0 : 0.0;
            for (int n = 0; n < 5; ++n)
            {
                Note nt; nt.start = 0.25 * n; nt.length = 0.25 + 0.125 * (n % 3); nt.pitch = 36 + (n * 7 + t) % 40; nt.velocity = 0.3f + 0.1f * (float) n;
                cl.notes.push_back(nt);
            }
            tr.clips.push_back(cl);
        }
        s.tracks.push_back(tr);
    }
    return s;
}

int main(int argc, char** argv)
{
    if (argc >= 3 && std::string(argv[1]) == "gen")
    {
        std::ofstream(argv[2], std::ios::binary) << ProjectFile::toJson(featureSong()).toStdString();
        return 0;
    }
    if (argc >= 4 && std::string(argv[1]) == "dump")
    {
        std::ifstream in(argv[2], std::ios::binary);
        std::stringstream ss; ss << in.rdbuf();
        Song song;
        if (!in || !ProjectFile::fromJson(juce::String(ss.str()), song)) { std::fprintf(stderr, "cannot load %s\n", argv[2]); return 1; }
        std::vector<double> v;
        engine::snapshot::write(song, v);
        std::ofstream(argv[3], std::ios::binary).write((const char*) v.data(), (std::streamsize) (v.size() * sizeof(double)));
        std::printf("%zu doubles, %zu tracks\n", v.size(), song.tracks.size());
        return 0;
    }
    std::fprintf(stderr, "usage: SnapshotDump gen <out.dawproj> | dump <in.dawproj> <out.bin>\n");
    return 2;
}
