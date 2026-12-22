// Desktop reference for the web port's file handling:
//   SnapshotDump gen  <out.dawproj>          writes a project that uses every feature (through ProjectFile::toJson)
//   SnapshotDump resave <in.dawproj> <out.dawproj> loads with the real loader and saves again (ProjectFile::fromJson + toJson)
//   SnapshotDump edit <in.dawproj> <out.dawproj> <op>... applies SongEdit operations in order, then tidyTakes, and saves. Ops (colon separated numbers):
//     split:track:clip:beat  move:fromTrack:clip:toTrack:start  moveby:track:clip:delta  trim:track:clip:start:end  loop:track:clip
//     dup:track:clip  delete:track:clip  transpose:track:semitones  addtrack  removetrack:track  paste:srcTrack:srcClip:track:beat
//     combine:track:clip:clip...  deletelane:track:lane  removerange:start:end  stretch:track:clip:factor  movetrack:from:to
//     moveto:track:clip:delta:dTrack:dLane  pasteclips:beat:track:clip:track:clip...  (copies of those clips of the song itself)
//     section:track:clip:track:clip...  dupsection:k  delsection:k  movesection:k:delta
//   SnapshotDump dump <in.dawproj> <out.bin> loads a project with the real loader and writes its engine snapshot (raw doubles)
// web/test_snapshot.mjs compares the dump with what the TypeScript side produces from the same file.
#include <cstdio>
#include <fstream>
#include <sstream>
#include "ProjectFile.h"
#include "../engine/SongEdit.h"
#include "../engine/SongSnapshot.h"

static Song featureSong()
{
    Song s;
    s.bpm = 97.5; s.masterVolume = 0.85f;
    s.tracks.clear();
    s.timeSigNum = 3; s.timeSigDen = 4; s.keyLock = 14;
    const Instrument inst[] = { Instrument::synth, Instrument::drums, Instrument::piano, Instrument::bass, Instrument::reeseBass, Instrument::xylophone,
                                Instrument::clarinet, Instrument::claves };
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
    // Take lanes, clip settings, muted notes, sections, markers (what the newer desktop versions added)
    {
        auto& tr = s.tracks[0];
        tr.minLanes = 4;
        tr.clips[1].lane = 1; tr.clips[1].start = 8.0;   // overlaps nothing on lane 1 after tidyTakes
        tr.clips[0].name = "Intro";
        tr.clips[0].arp = true;
        tr.clips[0].notes[1].muted = true;
        tr.clips[2].muted = true;
        tr.laneSet.resize(2);
        tr.laneSet[1].ownSound = true; tr.laneSet[1].cutoff = 0.3f; tr.laneSet[1].resonance = 0.4f;
        tr.laneSet[1].env.custom = true; tr.laneSet[1].env.attack = 0.05f; tr.laneSet[1].env.decay = 0.4f; tr.laneSet[1].env.sustain = 0.5f; tr.laneSet[1].env.release = 1.5f;
        tr.laneSet[1].ownPan = true; tr.laneSet[1].pan = -0.6f;
        tr.laneSet[1].ownArp = true; tr.laneSet[1].arp.on = true; tr.laneSet[1].arp.pattern = 2; tr.laneSet[1].arp.rate = 1; tr.laneSet[1].arp.octaves = 2; tr.laneSet[1].arp.gate = 0.4f;
        tr.laneSet[1].ownFx = true;
        { EffectSlot e; e.type = EffectType::delay; e.p[0] = 0.2f; e.p[1] = 0.3f; e.p[2] = 0.4f; tr.laneSet[1].effects.push_back(e); }
        tr.laneSet[1].muted = true;
        tr.laneAuto.resize(2);
        tr.laneAuto[1] = { { 0.0, 1.0f }, { 6.0, 0.25f } };
        // a clip with sound settings of its own
        auto& ov = tr.clips[2].over;
        ov.ownSound = true; ov.cutoff = 0.9f; ov.resonance = 0.2f; ov.ownPan = true; ov.pan = 0.5f;
        ov.ownArp = true; ov.arp.on = true; ov.arp.pattern = 4; ov.arp.rate = 3; ov.arp.octaves = 3; ov.arp.gate = 0.9f;
        ov.ownFx = true;
        { EffectSlot e; e.type = EffectType::reverb; e.p[0] = 0.7f; e.p[1] = 0.2f; e.p[2] = 0.1f; ov.effects.push_back(e); }
        s.tracks[1].drumOrder = { 1, 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15, 14 };
        s.tracks[3].clips[0].over.ownPan = true; s.tracks[3].clips[0].over.pan = -0.25f;
        s.markers = { { 0.0, "Start" }, { 16.0, "Drop" } };
        Section sec; sec.name = "A"; sec.start = 0.0; sec.end = 12.0; sec.firstTrack = 0; sec.lastTrack = 2;
        s.sections.push_back(sec);
        sec.name = "B"; sec.start = 16.0; sec.end = 28.0; sec.firstTrack = 1; sec.lastTrack = 1; sec.collapsed = true;
        s.sections.push_back(sec);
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
    if (argc >= 4 && std::string(argv[1]) == "resave")
    {
        std::ifstream in(argv[2], std::ios::binary);
        std::stringstream ss; ss << in.rdbuf();
        Song song;
        if (!in || !ProjectFile::fromJson(juce::String(ss.str()), song)) { std::fprintf(stderr, "cannot load %s\n", argv[2]); return 1; }
        std::ofstream(argv[3], std::ios::binary) << ProjectFile::toJson(song).toStdString();
        return 0;
    }
    if (argc >= 4 && std::string(argv[1]) == "edit")
    {
        std::ifstream in(argv[2], std::ios::binary);
        std::stringstream ss; ss << in.rdbuf();
        Song song;
        if (!in || !ProjectFile::fromJson(juce::String(ss.str()), song)) { std::fprintf(stderr, "cannot load %s\n", argv[2]); return 1; }
        for (int a = 4; a < argc; ++a)
        {
            std::vector<double> v; std::string name; std::stringstream parts(argv[a]); std::string item;
            std::getline(parts, name, ':');
            while (std::getline(parts, item, ':')) v.push_back(std::stod(item));
            auto n = [&](size_t i) { return i < v.size() ? v[i] : 0.0; };
            bool ok = false;
            if (name == "split")          ok = (bool) SongEdit::splitClip(song, (int) n(0), (int) n(1), n(2));
            else if (name == "move")      ok = (bool) SongEdit::moveClip(song, (int) n(0), (int) n(1), (int) n(2), n(3), v.size() > 4 ? (int) n(4) : -1);
            else if (name == "moveby")    ok = SongEdit::moveClipsBy(song, { { (int) n(0), (int) n(1) } }, n(2));
            else if (name == "trim")      ok = SongEdit::trimClip(song, (int) n(0), (int) n(1), n(2), n(3));
            else if (name == "loop")      ok = SongEdit::toggleLoop(song, (int) n(0), (int) n(1));
            else if (name == "dup")       ok = (bool) SongEdit::duplicateClip(song, (int) n(0), (int) n(1));
            else if (name == "delete")    ok = SongEdit::deleteClips(song, { { (int) n(0), (int) n(1) } });
            else if (name == "transpose") ok = SongEdit::transposeTrack(song, (int) n(0), (int) n(1));
            else if (name == "addtrack")  ok = SongEdit::addTrack(song) >= 0;
            else if (name == "removetrack") ok = SongEdit::removeTrack(song, (int) n(0));
            else if (name == "marker")      ok = SongEdit::addMarker(song, n(0), "Section " + std::to_string((int) n(0))) >= 0;
            else if (name == "movemarker")  ok = SongEdit::moveMarker(song, (int) n(0), n(1)) >= 0;
            else if (name == "delmarker")   ok = SongEdit::deleteMarker(song, (int) n(0));
            else if (name == "repeat")      ok = SongEdit::repeatSection(song, n(0), n(1), (int) n(2));
            else if (name == "combine")
            {
                std::vector<std::pair<int, int>> sel;
                for (size_t k = 1; k < v.size(); ++k) sel.emplace_back((int) v[0], (int) v[k]);
                ok = (bool) SongEdit::combineClips(song, sel);
            }
            else if (name == "deletelane")  ok = SongEdit::deleteLane(song, (int) n(0), (int) n(1));
            else if (name == "removerange") ok = SongEdit::removeRange(song, n(0), n(1));
            else if (name == "stretch")     ok = SongEdit::stretchClip(song, (int) n(0), (int) n(1), n(2));
            else if (name == "movetrack")   ok = SongEdit::moveTrack(song, (int) n(0), (int) n(1));
            else if (name == "moveto")      ok = !SongEdit::moveClipsTo(song, { { (int) n(0), (int) n(1) } }, n(2), (int) n(3), (int) n(4)).empty();
            else if (name == "pasteclips")
            {
                std::vector<std::pair<int, Clip>> group;
                for (size_t k = 1; k + 1 < v.size(); k += 2)
                    if (SongEdit::validClip(song, (int) v[k], (int) v[k + 1]))
                        group.emplace_back((int) v[k], song.tracks[(size_t) v[k]].clips[(size_t) v[k + 1]]);
                ok = !SongEdit::pasteClips(song, group, n(0)).empty();
            }
            else if (name == "section")
            {
                std::vector<std::pair<int, int>> sel;
                for (size_t k = 0; k + 1 < v.size(); k += 2) sel.emplace_back((int) v[k], (int) v[k + 1]);
                ok = SongEdit::createSection(song, sel) >= 0;
            }
            else if (name == "dupsection")  ok = SongEdit::duplicateSection(song, (int) n(0)) >= 0;
            else if (name == "delsection")  ok = SongEdit::deleteSection(song, (int) n(0));
            else if (name == "movesection") ok = SongEdit::moveSection(song, (int) n(0), n(1));
            else if (name == "paste")
            {
                if (SongEdit::validClip(song, (int) n(0), (int) n(1)))
                {
                    const Clip c = song.tracks[(size_t) n(0)].clips[(size_t) n(1)];
                    ok = (bool) SongEdit::pasteClip(song, c, (int) n(2), n(3));
                }
            }
            std::printf("%s -> %s\n", argv[a], ok ? "done" : "nothing");
        }
        for (auto& t : song.tracks) tidyTakes(t);
        std::ofstream(argv[3], std::ios::binary) << ProjectFile::toJson(song).toStdString();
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
