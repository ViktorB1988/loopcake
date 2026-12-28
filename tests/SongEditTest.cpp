// Standalone tests for SongEdit.h, Music.h and the engine/ core (no JUCE needed at all). Build: cmake -S tests -B build_tests && cmake --build build_tests --config Release
#include "../engine/SongEdit.h"
#include "../engine/Launchkey.h"
#include "../engine/Arpeggiator.h"
#include "../engine/Metronome.h"
#include "../engine/Mix.h"
#include "../engine/Scheduler.h"
#include <cstdio>
#include <memory>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static Clip mk(double start, double len, int lane = 0)
{
    Clip c; c.start = start; c.length = len; c.lane = lane; return c;
}
static Note note(double s, double l, int p) { Note n; n.start = s; n.length = l; n.pitch = p; return n; }

static Song twoTracks()
{
    Song s;
    s.tracks.resize(2);
    return s;
}

#include "../engine/Core.h"
#include "../engine/LiveQueue.h"
#include "../engine/DrumEngine.h"
#include "../engine/Effects.h"
#include "../engine/PianoEngine.h"
#include "../engine/SongSnapshot.h"
#include "../engine/SynthEngine.h"
#include "../engine/ToneEngine.h"
#include "../engine/InstrumentExtras.h"
#include "../Source/ClipGroup.h"

// Renders one note through an engine and returns the peak (0 = silence).
template <typename Eng>
static float peakOf(Eng& e, int note, bool hold)
{
    e.prepare(44100.0);
    std::vector<float> l(4410, 0.0f), r(4410, 0.0f);
    engine::AudioView v; v.numChannels = 2; v.numSamples = 4410; v.channel[0] = l.data(); v.channel[1] = r.data();
    std::vector<engine::MidiEvent> ev { engine::MidiEvent::noteOn(1, note, 100, 0) };
    if (!hold) ev.push_back(engine::MidiEvent::noteOff(1, note, 2000));
    e.render(v, ev, 0, 4410);
    float p = 0.0f;
    for (float x : l) p = std::max(p, std::abs(x));
    return p;
}

// Stands in for the plugin host and counts the note-ons a hosted instrument is sent.
struct NoteCounter : engine::InstrumentHost
{
    int ons = 0;
    void renderInstrument(int, engine::AudioView&, const std::vector<engine::MidiEvent>& events, bool) override
    {
        for (const auto& e : events)
            ons += e.isNoteOn() ? 1 : 0;
    }
};

int main()
{
    // --- the drum kit: a pad's sound can be changed
    {
        const auto play = [](int note, int& crossings)
        {
            engine::DrumEngine e;
            e.prepare(48000.0);
            std::vector<float> l(24000, 0.0f), r(24000, 0.0f);
            engine::AudioView v; v.numChannels = 2; v.numSamples = 24000; v.channel[0] = l.data(); v.channel[1] = r.data();
            e.render(v, { engine::MidiEvent::noteOn(1, note, 100, 0) }, 0, 24000);
            double sum = 0.0;
            crossings = 0;
            for (int i = 1; i < 24000; ++i)
            {
                sum += (double) l[(size_t) i] * l[(size_t) i];
                crossings += l[(size_t) i - 1] < 0.0f && l[(size_t) i] >= 0.0f ? 1 : 0;
            }
            return std::sqrt(sum / 24000.0);
        };
        int plain = 0, deep = 0, n = 0;
        const double normal = play(42, plain);   // the low tom
        DrumSound s;
        s.base = 6;
        s.tune = -12.0f;
        drumkit::set(6, s);
        CHECK(play(42, deep) > 0.01 && deep < plain * 3 / 4);
        s.level = 0.0f;
        drumkit::set(6, s);
        CHECK(play(42, n) < 1.0e-6);
        s = DrumSound();
        s.base = 6;
        drumkit::set(1, s);   // another pad takes over that sound
        drumkit::set(6, s);
        CHECK(std::abs(play(37, n) - normal) < normal * 0.05);
        for (int i = 0; i < drumPads; ++i)
        {
            s = DrumSound();
            s.base = i;
            drumkit::set(i, s);
        }
    }

    // --- every drum sound is heard, stays within bounds and ends
    for (int k = 0; k < drumSounds; ++k)
    {
        DrumSound s;
        s.base = k;
        drumkit::set(0, s);
        engine::DrumEngine e;
        e.prepare(48000.0);
        const int total = 48000 * 8;
        std::vector<float> l(total, 0.0f), r(total, 0.0f);
        engine::AudioView v; v.numChannels = 2; v.numSamples = total; v.channel[0] = l.data(); v.channel[1] = r.data();
        e.render(v, { engine::MidiEvent::noteOn(1, 36, 127, 0) }, 0, total);
        float peak = 0.0f, late = 0.0f;
        for (int i = 0; i < total; ++i)
        {
            peak = std::max(peak, std::abs(l[(size_t) i]));
            if (i > 48000 * 6)
                late = std::max(late, std::abs(l[(size_t) i]));
        }
        CHECK(peak > 0.04f && peak < 1.2f && late < 1.0e-4f);
        if (! (peak > 0.04f && peak < 1.2f && late < 1.0e-4f))
            std::printf("drum sound %d: peak %f, late %f\n", k, peak, late);
        drumkit::set(0, DrumSound { 0, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f });
    }

    // --- a hit with its own settings: kept in one number, and only that hit sounds different
    {
        const DrumSound plain { 0, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f }, deep { 0, -12.0f, 2.5f, 0.4f, 0.3f, 1.2f };
        DrumSound back = plain;
        applyDrumTone(packDrumTone(deep), back);
        CHECK(back.tune == -12.0f && back.length == 2.5f && std::abs(back.bright - 0.4f) < 1.0e-5f
              && std::abs(back.click - 0.3f) < 1.0e-5f && std::abs(back.level - 1.2f) < 1.0e-5f);
        CHECK(packDrumTone(plain) != 0 && packDrumTone(deep) < (1ull << 40));
        auto render = [](std::uint64_t tone)
        {
            engine::DrumEngine e;
            e.prepare(48000.0);
            std::vector<float> l(4800, 0.0f), r(4800, 0.0f);
            engine::AudioView v; v.numChannels = 2; v.numSamples = 4800; v.channel[0] = l.data(); v.channel[1] = r.data();
            auto on = engine::MidiEvent::noteOn(1, 36, 100, 0);
            on.tone = tone;
            e.render(v, { on }, 0, 4800);
            return l;
        };
        drumkit::set(0, plain);
        CHECK(render(0) == render(packDrumTone(plain)));
        CHECK(render(0) != render(packDrumTone(deep)));

        Note n;
        n.pitch = 36; n.tone = packDrumTone(deep); n.muted = true;
        Clip c;
        c.length = 4.0;
        c.notes = { n };
        Track t;
        t.instrument = Instrument::drums;
        t.clips = { c };
        Song song, read;
        song.tracks = { t };
        std::vector<double> data;
        engine::snapshot::write(song, data);
        CHECK(engine::snapshot::read(data.data(), data.size(), read));
        CHECK(read.tracks.size() == 1 && read.tracks[0].clips[0].notes[0].tone == n.tone && read.tracks[0].clips[0].notes[0].muted);
    }

    // --- the clips of a looped track or lane
    {
        Clip a, b;
        a.length = b.length = 4.0;
        b.lane = 1;
        Track t;
        t.clips = { a, b };
        Song song;
        song.tracks = { t };
        CHECK(SongEdit::clipsOfLane(song, 0, -1).size() == 2);
        CHECK((SongEdit::clipsOfLane(song, 0, 1) == std::vector<std::pair<int, int>> { { 0, 1 } }));
        CHECK(SongEdit::clipsOfLane(song, 3, -1).empty());
    }

    // --- a looped clip is found again after edits
    {
        Song s;
        s.tracks = { Track() };
        Clip a, b;
        a.length = b.length = 4.0;
        b.start = 4.0;
        Note n; n.pitch = 62; n.start = 0.0; n.length = 1.0; n.velocity = 0.8f;
        b.notes = { n };
        s.tracks[0].clips = { a, b };
        SongEdit::ClipMark m { 0, 1, b };
        s.tracks[0].clips.erase(s.tracks[0].clips.begin());   // the clip before it goes
        CHECK(SongEdit::followClip(s, m) && m.clip == 0);
        s.tracks[0].clips[0].start = 8.0;                     // moved
        CHECK(SongEdit::followClip(s, m) && m.clip == 0 && m.was.start == 8.0);
        s.tracks[0].clips[0].notes.push_back(n);              // edited
        CHECK(SongEdit::followClip(s, m));
        s.tracks[0].clips.clear();
        CHECK(! SongEdit::followClip(s, m));
    }

    // --- pasting notes into a clip
    {
        Song s;
        s.tracks = { Track() };
        Clip source;
        source.start = 8.0;
        source.length = 8.0;
        Note a; a.pitch = 60; a.start = 0.0; a.length = 1.0; a.velocity = 0.8f;
        Note b = a; b.pitch = 64; b.start = 5.0;
        source.notes = { a, b };
        Clip target;
        target.length = 4.0;
        target.notes = { a };
        s.tracks[0].clips = { target };
        CHECK(SongEdit::sameNotes(source, source) && ! SongEdit::sameNotes(source, target));
        CHECK(SongEdit::pasteNotesInto(s, source, 0, 0));   // grows to 8 beats, the note already there is not doubled
        CHECK(s.tracks[0].clips[0].length == 8.0 && s.tracks[0].clips[0].notes.size() == 2);
        Clip next;
        next.start = 4.0;
        s.tracks[0].clips = { target, next };
        CHECK(! SongEdit::pasteNotesInto(s, source, 0, 0) && s.tracks[0].clips[0].length == 4.0);
    }

    // --- the old ARP switch of a clip becomes an override of the arpeggiator
    {
        Track t;
        t.clips.resize(3);
        for (auto& c : t.clips)
            c.arp = true;
        t.clips[1].over.ownArp = true;   // already overridden (switched off): that wins
        clipArpToOverride(t);
        CHECK(! t.clips[0].arp && t.clips[0].over.ownArp && t.clips[0].over.arp.on);
        CHECK(! t.clips[1].arp && ! t.clips[1].over.arp.on);
        t.arp.on = true;   // the track arpeggiates anyway: no override needed
        t.clips[2] = Clip();
        t.clips[2].arp = true;
        clipArpToOverride(t);
        CHECK(! t.clips[2].arp && ! t.clips[2].over.ownArp);
    }

    // --- arpeggiator overrides reach a hosted plugin too
    for (const bool trackArp : { true, false })
        for (const bool viaLane : { false, true })
        {
            auto song = std::make_shared<Song>();
            song->bpm = 120.0;
            Track t;
            t.instrument = Instrument::vst;
            t.arp.on = trackArp;
            t.arp.rate = 2;
            Clip c;
            c.length = 4.0;
            Note note;
            note.pitch = 60; note.start = 0.0; note.length = 4.0; note.velocity = 0.8f;
            c.notes.push_back(note);
            t.clips.push_back(c);
            LaneSettings over;
            over.ownArp = true;
            over.arp = t.arp;
            over.arp.on = !trackArp;   // the override says the opposite of the track
            if (viaLane)
            {
                t.laneSet.resize(1);
                t.laneSet[0] = over;
            }
            else
                t.clips[0].over = over;
            song->tracks = { t };
            engine::Core core;
            core.prepare(48000.0);
            core.setInstrument(0, Instrument::vst);
            core.setSong(song);
            core.setPlaying(true);
            NoteCounter host;
            std::vector<float> l(480), r(480);
            float* out[2] = { l.data(), r.data() };
            for (int i = 0; i < 100; ++i)   // one second: two beats
                core.render(out, 2, 480, {}, &host);
            CHECK(trackArp ? host.ons == 1 : host.ons > 3);
            CHECK(arpAffects(song->tracks[0], 0) == !trackArp);
        }

    // --- the equalizer of a track
    {
        const auto loud = [](const Eq& eq, double freq)   // the level of a tone after it, in dB
        {
            TrackEqProcessor fx;
            std::vector<float> x(48000);
            for (int i = 0; i < 48000; ++i)
                x[(size_t) i] = (float) std::sin(2.0 * 3.14159265358979 * freq * i / 48000.0);
            for (int at = 0; at < 48000; at += 480)
            {
                float* data[1] = { x.data() + at };
                fx.process(eq, data, 1, 480, 48000.0);
            }
            double sum = 0.0;   // (the average: the highest sample of a high tone can miss its top)
            for (int i = 24000; i < 48000; ++i)
                sum += (double) x[(size_t) i] * x[(size_t) i];
            return 10.0 * std::log10(2.0 * sum / 24000.0);
        };
        Eq eq;
        CHECK(std::abs(loud(eq, 500.0)) < 0.01);
        eq.gain[1] = 12.0f;
        CHECK(std::abs(loud(eq, 500.0) - 12.0) < 0.2 && std::abs(loud(eq, 8000.0)) < 0.5);
        eq.gain[1] = 0.0f;
        eq.gain[0] = -12.0f;
        eq.gain[3] = 6.0f;
        CHECK(std::abs(loud(eq, 30.0) + 12.0) < 0.5 && std::abs(loud(eq, 16000.0) - 6.0) < 0.5);
        eq.on = false;
        CHECK(std::abs(loud(eq, 30.0)) < 0.01);
    }
    // --- addTrack / removeTrack
    {
        Song s; s.tracks.resize(1);
        CHECK(SongEdit::addTrack(s) == 1 && s.tracks[1].name == "Track 2");
        while ((int) s.tracks.size() < maxTracks) SongEdit::addTrack(s);
        CHECK(SongEdit::addTrack(s) == -1);
        CHECK(SongEdit::removeTrack(s, 0) && (int) s.tracks.size() == maxTracks - 1);
        Song one; one.tracks.resize(1);
        CHECK(!SongEdit::removeTrack(one, 0));
        CHECK(!SongEdit::removeTrack(s, 99));
    }
    // --- edgeSnap: a dragged clip lines up with another clip's start or end, also off the grid
    {
        Song e;
        e.tracks.resize(2);
        Clip a; a.start = 4.5; a.length = 4.0;
        Clip b; b.start = 20.0; b.length = 2.0;
        e.tracks[0].clips = { a };
        e.tracks[1].clips = { b };
        CHECK(SongEdit::edgeSnap(e, { { 1, 0 } }, 4.4, 2.0, 0.2) == 4.5);    // start to start, across tracks
        CHECK(SongEdit::edgeSnap(e, { { 1, 0 } }, 8.6, 2.0, 0.2) == 8.5);    // start to end
        CHECK(SongEdit::edgeSnap(e, { { 1, 0 } }, 6.6, 2.0, 0.2) == 6.5);    // end to end
        CHECK(SongEdit::edgeSnap(e, { { 1, 0 } }, 12.0, 2.0, 0.2) == 12.0);  // nothing close
        CHECK(SongEdit::edgeSnap(e, { { 1, 0 } }, 20.1, 2.0, 0.2) == 20.1);  // not to itself
        CHECK(SongEdit::edgeSnap(e, { { 1, 0 }, { 0, 0 } }, 4.4, 2.0, 0.2) == 4.4);   // not to clips that move along
    }

    // --- Launchkey: what arrives on the DAW port
    {
        using namespace Launchkey;
        CHECK(parse(0x90, 96, 100).kind == Kind::stepPad && parse(0x90, 112, 100).index == 8);
        CHECK(parse(0x99, 36, 90).kind == Kind::drumPad && parse(0x99, 36, 90).index == 8);
        CHECK(parse(0x99, 36, 0).kind == Kind::drumPadUp && parse(0x89, 40, 64).index == 0);
        CHECK(parse(0xbf, 21, 5).kind == Kind::knob && parse(0xbf, 28, 5).index == 7);
        CHECK(parse(0xb0, play, 127).kind == Kind::button && parse(0xb6, 29, dawLayout).kind == Kind::padLayout);
        CHECK(parse(0xbe, 21, 127).kind == Kind::none && parse(0x90, 60, 100).kind == Kind::none);
        CHECK(paletteColour(0xff6060) == 5 && paletteColour(0x60c0ff) == 41);
        // step pads: playhead white, pulsing red while recording, beats in the tint, a glow on every fourth step
        CHECK(stepLight(3, 16, true, false, true, 9).colour == white && ! stepLight(3, 16, true, false, true, 9).pulse);
        CHECK(stepLight(3, 16, true, true, false, 9).colour == red && stepLight(3, 16, true, true, false, 9).pulse);
        CHECK(stepLight(4, 16, false, true, true, 9).colour == 9 && stepLight(4, 16, false, false, false, 9).colour == faint);
        CHECK(stepLight(5, 16, false, false, false, 9).colour == off && stepLight(16, 16, false, false, false, 9).colour == off);
        CHECK(stepLight(5, 16, false, false, true, 9).colour == 11 && stepLight(8, 16, false, false, true, 9).colour == 9);
        // Synth beats at middle C are drum pad 8 once the track plays drums.
        std::vector<Note> beats(1);
        beats[0].pitch = 60;
        beats[0].start = 1.0;
        CHECK(soundToShow(beats, 0, true, 4.0) == 8 && soundToShow(beats, 8, true, 4.0) == 8);
        CHECK(soundToShow(beats, 8, false, 4.0) == 0);
        CHECK(soundToShow(beats, 3, true, 1.0) == 3);   // nothing inside the clip: stays
        CHECK(soundToShow(std::vector<Note>(), -12, true, 4.0) == 0);
    }

    // --- moveClip: same track, onto another clip -> nearest free spot, never overlapping
    {
        Song s = twoTracks();
        s.tracks[0].clips = { mk(0, 4), mk(8, 4) };
        auto r = SongEdit::moveClip(s, 0, 0, 0, 7.0);   // wants 7..11, overlaps clip at 8
        CHECK(r.ok && r.track == 0 && r.clip == 1);     // moved clip is appended (index 1 after erase+push)
        const auto& cl = s.tracks[0].clips;
        CHECK(cl.size() == 2);
        for (auto& a : cl) for (auto& b : cl) if (&a != &b) CHECK(!(a.start < b.start + b.length && b.start < a.start + a.length));
        // to another track, lane reset, negative start clamped
        Song s2 = twoTracks();
        s2.tracks[0].clips = { mk(2, 4, 1) };
        auto r2 = SongEdit::moveClip(s2, 0, 0, 1, -5.0);
        CHECK(r2.ok && r2.track == 1 && r2.clip == 0);
        CHECK(s2.tracks[0].clips.empty() && s2.tracks[1].clips.size() == 1);
        CHECK(s2.tracks[1].clips[0].start == 0.0 && s2.tracks[1].clips[0].lane == 0);
        CHECK(!SongEdit::moveClip(s2, 0, 0, 1, 0));      // no clip left
        CHECK(!SongEdit::moveClip(s2, 1, 0, 7, 0));      // bad target
    }
    // --- moveClipsBy
    {
        Song s = twoTracks();
        s.tracks[0].clips = { mk(1, 2) }; s.tracks[1].clips = { mk(4, 2) };
        CHECK(SongEdit::moveClipsBy(s, { {0, 0}, {1, 0}, {5, 5} }, -2.0));
        CHECK(s.tracks[0].clips[0].start == 0.0);        // clamped at 0
        CHECK(s.tracks[1].clips[0].start == 2.0);
        CHECK(!SongEdit::moveClipsBy(s, { {9, 9} }, 1.0));
    }
    // --- trimClip
    {
        Song s = twoTracks();
        Clip c = mk(4, 8); c.notes = { note(0, 1, 60), note(6, 1, 62) };
        s.tracks[0].clips = { c };
        CHECK(SongEdit::trimClip(s, 0, 0, 6.0, 12.0));   // cut 2 beats from the start
        auto& t = s.tracks[0].clips[0];
        CHECK(t.start == 6.0 && t.length == 6.0);
        CHECK(t.notes.size() == 2 && t.notes[0].start == -2.0 && t.notes[1].start == 4.0);   // notes keep their timeline place, none deleted
        CHECK(!SongEdit::trimClip(s, 0, 0, 6.0, 6.5));   // too short
        CHECK(!SongEdit::trimClip(s, 0, 5, 0, 8));       // bad index
        // looped clip: notes are not shifted
        Song l = twoTracks();
        Clip lc = mk(0, 8); lc.patternLength = 4; lc.notes = { note(1, 1, 60) };
        l.tracks[0].clips = { lc };
        CHECK(SongEdit::trimClip(l, 0, 0, 2.0, 8.0));
        CHECK(l.tracks[0].clips[0].notes[0].start == 1.0 && l.tracks[0].clips[0].start == 2.0);
        // never into a neighbour
        Song n = twoTracks();
        n.tracks[0].clips = { mk(0, 4), mk(8, 4) };
        SongEdit::trimClip(n, 0, 0, 0.0, 20.0);
        CHECK(n.tracks[0].clips[0].start + n.tracks[0].clips[0].length <= 8.0 + 1e-9);
    }
    // --- toggleLoop
    {
        Song s = twoTracks();
        Clip c = mk(0, 4); c.notes = { note(0, 1, 60) };
        s.tracks[0].clips = { c };
        CHECK(SongEdit::toggleLoop(s, 0, 0) && s.tracks[0].clips[0].patternLength == 4.0);
        s.tracks[0].clips[0].length = 8.0;                 // dragged out: two repeats
        CHECK(SongEdit::toggleLoop(s, 0, 0));
        CHECK(s.tracks[0].clips[0].patternLength <= 0.0 && s.tracks[0].clips[0].notes.size() == 2);   // repeats baked
        CHECK(!SongEdit::toggleLoop(s, 3, 0));
    }
    // --- duplicate / paste
    {
        Song s = twoTracks();
        s.tracks[0].clips = { mk(0, 4), mk(8, 4) };
        auto r = SongEdit::duplicateClip(s, 0, 0);
        CHECK(r.ok && r.track == 0 && r.clip == 2);
        CHECK(s.tracks[0].clips[2].start >= 4.0 && s.tracks[0].clips[2].start + 4.0 <= 8.0 + 1e-9 || s.tracks[0].clips[2].start >= 12.0);
        CHECK(!SongEdit::duplicateClip(s, 0, 9));
        Clip src = mk(100, 2); src.lane = 3; src.notes = { note(0, 1, 64) };
        auto p = SongEdit::pasteClip(s, src, 1, 5.1);
        CHECK(p.ok && p.track == 1 && p.clip == 0);
        CHECK(s.tracks[1].clips[0].start == 5.0 && s.tracks[1].clips[0].lane == 0 && s.tracks[1].clips[0].notes.size() == 1);
        src.notes[0].looped = true;                        // a copy does not join the loop of single notes
        auto p2 = SongEdit::pasteClip(s, src, 1, 5.0);     // lands after the existing clip, not on top
        CHECK(p2.ok && !s.tracks[1].clips[(size_t) p2.clip].notes[0].looped);
        CHECK(p2.ok && s.tracks[1].clips[1].start >= 7.0);
        CHECK(!SongEdit::pasteClip(s, src, -1, 0));
        auto p3 = SongEdit::pasteClip(s, src, 1, -3.0);
        CHECK(p3.ok);
    }
    // --- clipAt / splitClip
    {
        Song s = twoTracks();
        Clip c = mk(4, 8, 2);
        c.notes = { note(0, 1, 60), note(3, 2, 62), note(6, 1, 64) };   // middle one crosses the cut at 5
        s.tracks[0].clips = { c };
        CHECK(SongEdit::clipAt(s, 0, 6.0) == 0 && SongEdit::clipAt(s, 0, 4.0) == -1 && SongEdit::clipAt(s, 0, 20.0) == -1);
        auto r = SongEdit::splitClip(s, 0, 0, 9.1);       // rounds to 9.0 => cut at 5
        CHECK(r.ok && r.track == 0 && r.clip == 0);
        auto& cl = s.tracks[0].clips;
        CHECK(cl.size() == 2);
        CHECK(cl[0].start == 4 && cl[0].length == 5 && cl[1].start == 9 && cl[1].length == 3);
        CHECK(cl[0].lane == 2 && cl[1].lane == 2);
        CHECK(cl[0].notes.size() == 2 && cl[1].notes.size() == 1 && cl[1].notes[0].start == 1.0);   // notes 0..1 and 3..5 stay left, 6..7 moves right
        Song x = twoTracks();
        Clip cc = mk(0, 8); cc.notes = { note(2, 4, 60) };   // 2..6, cut at 4
        x.tracks[0].clips = { cc };
        CHECK(SongEdit::splitClip(x, 0, 0, 4.0).ok);
        auto& xl = x.tracks[0].clips;
        CHECK(xl[0].notes.size() == 1 && xl[0].notes[0].start == 2 && xl[0].notes[0].length == 2);
        CHECK(xl[1].notes.size() == 1 && xl[1].notes[0].start == 0 && xl[1].notes[0].length == 2);
        CHECK(!SongEdit::splitClip(x, 0, 0, 0.0));        // playhead at the clip start
        CHECK(!SongEdit::splitClip(x, 0, 0, 100.0));
        CHECK(!SongEdit::splitClip(x, 0, 9, 4.0));
    }
    // --- deleteClips: highest numbers first, several tracks, bad entries ignored
    {
        Song s = twoTracks();
        s.tracks[0].clips = { mk(0, 1), mk(2, 1), mk(4, 1) };
        s.tracks[1].clips = { mk(0, 1), mk(2, 1) };
        CHECK(SongEdit::deleteClips(s, { {0, 0}, {0, 2}, {1, 1}, {7, 7} }));
        CHECK(s.tracks[0].clips.size() == 1 && s.tracks[0].clips[0].start == 2.0);
        CHECK(s.tracks[1].clips.size() == 1 && s.tracks[1].clips[0].start == 0.0);
        CHECK(!SongEdit::deleteClips(s, { {9, 9} }));
    }
    // --- transposeTrack
    {
        Song s = twoTracks();
        Clip c = mk(0, 4); c.notes = { note(0, 1, 60), note(1, 1, 126), note(2, 1, 2) };
        s.tracks[0].clips = { c };
        CHECK(SongEdit::transposeTrack(s, 0, 12));
        CHECK(s.tracks[0].clips[0].notes[0].pitch == 72 && s.tracks[0].clips[0].notes[1].pitch == 127);   // clamped
        CHECK(SongEdit::transposeTrack(s, 0, -12));
        CHECK(!SongEdit::transposeTrack(s, 0, 0) && !SongEdit::transposeTrack(s, 5, 1));
    }
    // --- Music helpers
    {
        CHECK(Music::scaleMask(0, false) == 0xAB5);                       // C major
        CHECK(Music::scaleMask(9, true) == 0xAB5);                        // A minor holds the same notes
        CHECK(Music::keyMask(-1) == 0 && Music::keyMask(12 + 9) == 0xAB5);
        CHECK(Music::keyName(0) == "C major" && Music::keyName(12 + 9) == "A minor" && Music::keyName(3, true) == "Eb minor");
        CHECK(!Music::isBlackKey(60) && Music::isBlackKey(61) && Music::isBlackKey(70) && !Music::isBlackKey(71));
        CHECK(Music::nearestInMask(0xAB5, 61) == 60);                     // C# is between C and D: ties go down
        CHECK(Music::nearestInMask(0xAB5, 62) == 62);
        CHECK(Music::nearestInMask(0xAB5, 0) == 0 && Music::nearestInMask(0xAB5, 127) == 127);
        CHECK(Music::nearestInMask(0, 61) == 61);                         // no scale: unchanged
        CHECK(Music::nextScaleNote(0xAB5, 60, 3, 4) == 64);               // third above C in C major
        CHECK(Music::nextScaleNote(0xAB5, 64, 3, 4) == 67);
        double w[12] = {}; w[0] = 4; w[4] = 2; w[7] = 2; w[2] = 1;
        int tonic = -1; bool minor = true;
        Music::detectKey(w, tonic, minor);
        CHECK(tonic == 0 && !minor);
        Song s; s.tracks.resize(1);
        Clip c = mk(0, 4); c.notes = { note(0, 1, 57), note(1, 1, 60), note(2, 1, 64), note(3, 2, 57) };   // A C E A
        s.tracks[0].clips = { c };
        int tn = -1; bool mn = false;
        CHECK(detectTrackKey(s.tracks[0], tn, mn) && tn == 9 && mn);      // A minor
    }
    // --- engine core: scheduler, arpeggiator, metronome, mix
    {
        // Scheduler: note-offs before note-ons, positions inside the block, solo filter
        Song s; s.tracks.resize(2);
        Clip c = mk(0, 4); c.notes = { note(0, 1, 60), note(1, 1, 62) };   // 60 ends exactly when 62 starts
        s.tracks[0].clips = { c };
        s.tracks[1].clips = { c };
        std::vector<engine::MidiEvent> ev;
        engine::PlaybackFilter all;
        const double spb = 1000.0;                                       // samples per beat
        engine::scheduleTrack(s, 0, all, 0.5, 1.5, spb, 1000, false, ev);   // block covers beats 0.5 .. 1.5
        CHECK(ev.size() == 2);
        CHECK(ev[0].isNoteOff() && ev[0].note() == 60 && ev[0].pos == 500);  // off first ...
        CHECK(ev[1].isNoteOn() && ev[1].note() == 62 && ev[1].pos == 500);   // ... then the next note on
        ev.clear();
        engine::scheduleTrack(s, 0, all, 0.5, 1.5, spb, 1000, true, ev);     // restart inside note 60 (0..1): sounding at 0.5
        CHECK(ev.size() == 3 && ev[1].isNoteOn() && ev[1].note() == 60 && ev[1].pos == 0 && ev[2].note() == 62);   // restart on, then the next note
        s.tracks[0].clips[0].notes[1].muted = true;                          // a muted note makes no sound (neither on nor off)
        ev.clear(); engine::scheduleTrack(s, 0, all, 0.5, 1.5, spb, 1000, false, ev);
        CHECK(ev.size() == 1 && ev[0].isNoteOff() && ev[0].note() == 60);
        s.tracks[0].clips[0].notes[1].muted = false;
        s.tracks[0].clips[0].arp = true;                                     // notes of a clip with ARP carry channel 2 (Core arpeggiates them)
        ev.clear(); engine::scheduleTrack(s, 0, all, 0.5, 1.5, spb, 1000, false, ev);
        CHECK(ev.size() == 2 && (ev[0].status & 0x0F) == 1 && (ev[1].status & 0x0F) == 1);
        s.tracks[0].clips[0].arp = false;
        std::vector<std::pair<int, int>> solo { {1, 0} };
        engine::PlaybackFilter f1 { &solo, -1, false };
        ev.clear(); engine::scheduleTrack(s, 0, f1, 0.0, 1.0, spb, 1000, false, ev);
        CHECK(ev.empty());                                              // track 0's clip is not highlighted
        ev.clear(); engine::scheduleTrack(s, 1, f1, 0.0, 1.0, spb, 1000, false, ev);
        CHECK(!ev.empty());
        engine::PlaybackFilter f2 { nullptr, 1, false };                 // only track 1 plays
        CHECK(!f2.allows(0, 0) && f2.allows(1, 0));
        engine::PlaybackFilter f3 { nullptr, 1, true };                  // ... but everything plays while recording
        engine::PlaybackFilter f4 { nullptr, -1, false, 0b101 };         // tracks 0 and 2 soloed by the user
        CHECK(f4.allows(0, 0) && !f4.allows(1, 0) && f4.allows(2, 0));
        engine::PlaybackFilter f5 { nullptr, 1, true, 0b100 };           // user solo also counts while recording
        CHECK(!f5.allows(1, 0) && f5.allows(2, 0));
        engine::PlaybackFilter f6 { &solo, -1, false, 0b100 };           // highlighted clips still win
        CHECK(f6.allows(solo[0].first, solo[0].second));
        CHECK(f3.allows(0, 0));

        // Clips pasted from another project keep their place; missing tracks come with them.
        {
            Song there, here;
            there.tracks.resize(3);
            there.tracks[2].name = "Bass";
            there.tracks[2].volume = 0.25f;
            here.tracks.resize(1);
            Clip a; a.start = 8.0; a.length = 4.0;
            Clip b; b.start = 12.0; b.length = 4.0;
            const auto placed = SongEdit::pasteFromProject(here, { { 0, a }, { 2, b } }, there.tracks);
            CHECK(placed.size() == 2 && here.tracks.size() == 3 && here.tracks[1].clips.empty());   // the gap is kept
            CHECK(here.tracks[2].name == "Bass" && here.tracks[2].volume == 0.25f);
            CHECK(here.tracks[0].clips[0].start == 8.0 && here.tracks[2].clips[0].start == 12.0);
            const auto again = SongEdit::pasteFromProject(here, { { 0, a }, { 2, b } }, there.tracks);
            CHECK(again.size() == 2 && again[1].first == 2 && here.tracks.size() == 3);   // no further track
            Song other;
            other.tracks.resize(3);
            const auto onThird = SongEdit::pasteFromProject(other, { { 0, a } }, there.tracks, 2);   // the highlighted track
            CHECK(onThird.size() == 1 && onThird[0].first == 2 && other.tracks.size() == 3);
        }

        // Arpeggiator: pattern Up over a held chord, 1/16 steps (stepLen 250 samples at 1000 samples per beat)
        engine::Arpeggiator arp;
        Arp cfg; cfg.on = true; cfg.pattern = 0; cfg.rate = 2; cfg.octaves = 1; cfg.gate = 0.5f;
        std::vector<engine::MidiEvent> in, out;
        in.push_back(engine::MidiEvent::noteOn(1, 64, 100, 0));
        in.push_back(engine::MidiEvent::noteOn(1, 60, 100, 0));
        in.push_back(engine::MidiEvent::noteOn(1, 67, 100, 0));
        arp.process(in, out, 1000, cfg, 0.0, 250.0, false);
        std::vector<int> played;
        for (auto& e : out) if (e.isNoteOn()) played.push_back(e.note());
        CHECK((played == std::vector<int>{ 60, 64, 67, 60 }));          // up through the chord, then around
        int offs = 0; for (auto& e : out) if (e.isNoteOff()) ++offs;
        CHECK(offs >= 3);                                               // every step releases its note
        Arp off = cfg; off.on = false;
        in.clear(); in.push_back(engine::MidiEvent::noteOn(1, 50, 90, 10));
        arp.process(in, out, 100, off, 1000.0, 250.0, false);           // switched off: lets go, passes notes through
        CHECK(!arp.wasOn && !out.empty() && out.back().isNoteOn() && out.back().note() == 50);

        // ... and the log tells the screen when it played which held note, also an octave up.
        engine::Arpeggiator logArp;
        engine::ArpLog log;
        Arp two = cfg; two.octaves = 2;
        in.clear();
        in.push_back(engine::MidiEvent::noteOn(1, 60, 100, 100));       // between two steps: heard from the next one
        logArp.process(in, out, 1000, two, 0.0, 250.0, false, &log, 5000);
        CHECK(!log.sounded(60, 5100) && log.sounded(60, 5250) && log.sounded(60, 5374));
        CHECK(!log.sounded(60, 5375));                                  // the gate closed
        CHECK(log.level(60, 5300, 100) == 1.0f && std::abs(log.level(60, 5400, 100) - 0.75f) < 0.01f && log.level(60, 5480, 100) == 0.0f);   // fades out
        CHECK(log.sounded(60, 5500) && !log.sounded(72, 5500));         // the octave step still lights the held note
        in.clear();
        logArp.process(in, out, 100, two, 1000.0, 250.0, false, &log, 6000);
        CHECK(log.sounded(60, 6050));
        logArp.process(in, out, 100, off, 1100.0, 250.0, false, &log, 6100);   // switched off: the entry is closed
        CHECK(!log.sounded(60, 6100));

        // Metronome
        engine::ClickTriggers ct;
        CHECK(!engine::computeClicks(0.0, 2.0, spb, 2000, -1.0e9, true, 1.0, ct));
        CHECK(ct.count == 2 && ct.pos[0] == 0 && ct.accent[0] && ct.pos[1] == 1000 && !ct.accent[1]);
        engine::ClickTriggers ci;
        CHECK(!engine::computeClicks(-3.0, -1.5, spb, 1500, 0.0, false, 1.0, ci));   // count-in: clicks at -3, -2 (always audible)
        CHECK(ci.count == 2 && ci.accent[0] && !ci.accent[1]);
        engine::ClickTriggers co;
        CHECK(engine::computeClicks(0.0, 1.0, spb, 1000, 0.0, false, 1.0, co) && co.count == 0);   // count-in just ended
        engine::ClickGenerator gen;
        CHECK(!gen.active());
        gen.trigger(true);
        int len = 0; float peak = 0.0f;
        while (gen.active() && len < 10000) { peak = std::max(peak, std::abs(gen.tick(44100.0))); ++len; }
        CHECK(len == (int) (0.06 * 44100.0) + 1 && peak > 0.0f && peak <= 0.3f);

        // Mix
        CHECK(engine::panSide(0, 0.5f) == 0.5f && engine::panSide(1, 0.5f) == 1.0f && engine::panSide(1, -0.5f) == 0.5f && engine::panSide(2, 0.5f) == 1.0f);
        Track tr; tr.volumeAuto = { {0.0, 0.0f}, {4.0, 1.0f} };
        const double spbMix = 60.0 / 120.0 * 44100.0;
        auto g = engine::trackGain(&tr, 0.8f, false, 2.0 * spbMix, 441, true, 44100.0, 120.0);   // beat 2: automation at 0.5
        CHECK(std::abs(g.start - 0.4f) < 1e-4f && g.end > g.start && g.loudest == g.end);
        CHECK(engine::trackGain(&tr, 0.8f, true, 0.0, 441, true, 44100.0, 120.0).loudest == 0.0f);   // muted
        CHECK(engine::trackGain(nullptr, 0.7f, false, 0.0, 441, false, 44100.0, 120.0).start == 0.7f);
        engine::StopFade fade;
        fade.begin(1000);
        float a = 0, b = 0;
        CHECK(fade.active() && fade.endsWithin(1000) && !fade.endsWithin(999));
        CHECK(!fade.step(400, a, b) && a == 1.0f && std::abs(b - 0.6f) < 1e-6f);
        CHECK(fade.step(1000, a, b) && b == 0.0f && !fade.active());
    }
    // Voice engines and effects run without JUCE.
    {
        engine::SynthEngine synth; engine::PianoEngine piano; engine::DrumEngine drums; engine::ToneEngine tone;
        piano.setParams(&synth.params); drums.setParams(&synth.params); tone.setParams(&synth.params);
        CHECK(peakOf(synth, 60, true) > 0.01f);
        CHECK(peakOf(piano, 60, true) > 0.01f);
        CHECK(peakOf(drums, 36, true) > 0.01f);
        CHECK(peakOf(tone, 48, true) > 0.01f);
        engine::SynthEngine quiet;
        CHECK(peakOf(quiet, 60, false) > 0.0f);
        for (auto type : { EffectType::delay, EffectType::reverb, EffectType::chorus, EffectType::distortion, EffectType::compressor })
        {
            auto fx = engine::makeEffect(type);
            fx->prepare(44100.0);
            std::vector<float> l(1000, 0.5f), r(1000, 0.5f);
            engine::AudioView v; v.numChannels = 2; v.numSamples = 1000; v.channel[0] = l.data(); v.channel[1] = r.data();
            fx->process(v, 120.0);
            CHECK(std::isfinite(l[999]) && std::isfinite(r[999]));
        }
        CHECK(engine::makeEffect(EffectType::none) == nullptr);
    }
    // Distortion on a high note: hardly any false tones (aliasing) besides the note and its overtones.
    {
        auto fx = engine::makeEffect(EffectType::distortion);
        fx->prepare(44100.0);
        fx->p[0].store(0.3f); fx->p[1].store(1.0f); fx->p[2].store(1.0f);
        constexpr int n = 4410, lead = 2000, cycles = 419;   // 4190 Hz, whole cycles in the measured part
        const double w = 6.283185307179586 * cycles / n;
        std::vector<float> l(lead + n), r(lead + n);
        for (int i = 0; i < lead + n; ++i) l[(size_t) i] = r[(size_t) i] = 0.5f * (float) std::sin(w * i);
        engine::AudioView v; v.numChannels = 2; v.numSamples = lead + n; v.channel[0] = l.data(); v.channel[1] = r.data();
        fx->process(v, 120.0);
        double total = 0.0;
        for (int i = 0; i < n; ++i) total += (double) l[(size_t) (lead + i)] * l[(size_t) (lead + i)] / n;
        auto power = [&](int harmonic)
        {
            double re = 0.0, im = 0.0;
            for (int i = 0; i < n; ++i) { re += l[(size_t) (lead + i)] * std::cos(w * harmonic * i); im += l[(size_t) (lead + i)] * std::sin(w * harmonic * i); }
            return 2.0 * (re * re + im * im) / ((double) n * n);
        };
        const double note = power(1), rest = total - note - power(3) - power(5);
        const double falseDb = 10.0 * std::log10(std::max(rest, 1.0e-12) / note);
        std::printf("distortion at 4190 Hz: false tones %.1f dB below the note\n", -falseDb);
        CHECK(falseDb < -40.0);
    }
    // It drives high notes less than low ones: two high notes together stay clear, a low note still gets its grit.
    {
        constexpr int n = 4410, lead = 4000;
        const double step = 6.283185307179586 / n;   // one cycle in the measured part (10 Hz)
        // The share (dB) of what comes out that is none of the tones that went in.
        auto added = [&](std::vector<int> tones)
        {
            auto fx = engine::makeEffect(EffectType::distortion);
            fx->prepare(44100.0);
            fx->p[0].store(0.3f); fx->p[1].store(0.7f); fx->p[2].store(1.0f);
            std::vector<float> l(lead + n), r(lead + n);
            for (int i = 0; i < lead + n; ++i)
            {
                double x = 0.0;
                for (int t : tones) x += 0.4 / (double) tones.size() * std::sin(step * t * i);
                l[(size_t) i] = r[(size_t) i] = (float) x;
            }
            engine::AudioView v; v.numChannels = 2; v.numSamples = lead + n; v.channel[0] = l.data(); v.channel[1] = r.data();
            fx->process(v, 120.0);
            double total = 0.0, kept = 0.0;
            for (int i = 0; i < n; ++i) total += (double) l[(size_t) (lead + i)] * l[(size_t) (lead + i)] / n;
            for (int t : tones)
            {
                double re = 0.0, im = 0.0;
                for (int i = 0; i < n; ++i) { re += l[(size_t) (lead + i)] * std::cos(step * t * i); im += l[(size_t) (lead + i)] * std::sin(step * t * i); }
                kept += 2.0 * (re * re + im * im) / ((double) n * n);
            }
            return 10.0 * std::log10(std::max(total - kept, 1.0e-12) / kept);
        };
        const double high = added({ 105, 132 }), low = added({ 11 });
        std::printf("distortion: added tones %.1f dB below two high notes, %.1f dB below a low one\n", -high, -low);
        CHECK(high < -20.0);
        CHECK(low > -18.0);
    }
    // The sequencer core plays, records and reports its position without JUCE.
    {
        engine::Core core;
        core.prepare(44100.0);
        auto song = std::make_shared<Song>();
        song->bpm = 120.0; song->tracks.resize(1);
        Clip c; c.start = 0; c.length = 4;
        Note note; note.start = 0; note.length = 2; note.pitch = 60; note.velocity = 0.8f;
        c.notes.push_back(note);
        song->tracks[0].clips.push_back(c);
        core.setSong(song);
        core.setInstrument(0, Instrument::synth);
        core.setMetronome(false);
        core.setRecording(true);
        core.setPlaying(true);
        std::vector<float> l(441), r(441);
        float* ch[2] = { l.data(), r.data() };
        std::vector<engine::MidiEvent> none, live { engine::MidiEvent::noteOn(1, 64, 90, 10) };
        float peak = 0.0f;
        for (int b = 0; b < 100; ++b)
        {
            core.render(ch, 2, 441, b == 5 ? live : none, nullptr);
            for (float x : l) peak = std::max(peak, std::abs(x));
        }
        CHECK(peak > 0.01f);
        CHECK(std::abs(core.getPositionBeats() - 100 * 441 / (0.5 * 44100.0)) < 1e-6);
        std::vector<engine::RecEvent> rec;
        core.drainRecorded(rec);
        CHECK(rec.size() == 1 && rec[0].data[1] == 64 && rec[0].samplePos == 5 * 441 + 10);
        core.setPlaying(false);
        core.render(ch, 2, 441, none, nullptr);   // stop: fades out, no crash
        CHECK(core.takeMasterPeak() > 0.0f);
    }
    // A take lane with its own volume line is mixed on its own: a flat zero line silences that lane only.
    {
        auto peakWith = [](bool lane0, bool lane1, bool silenceLane1)
        {
            engine::Core core;
            core.prepare(44100.0);
            auto song = std::make_shared<Song>();
            song->bpm = 120.0; song->tracks.resize(1);
            Note note; note.start = 0; note.length = 2; note.pitch = 60; note.velocity = 0.8f;
            for (int lane = 0; lane < 2; ++lane)
            {
                if ((lane == 0 && !lane0) || (lane == 1 && !lane1)) continue;
                Clip c; c.start = 0; c.length = 4; c.lane = lane; c.notes.push_back(note);
                song->tracks[0].clips.push_back(c);
            }
            if (silenceLane1)
                song->tracks[0].laneAuto = { {}, { { 0.0, 0.0f } } };
            core.setSong(song);
            core.setInstrument(0, Instrument::synth);
            core.setMetronome(false);
            core.setPlaying(true);
            std::vector<float> l(441), r(441);
            float* ch[2] = { l.data(), r.data() };
            std::vector<engine::MidiEvent> none;
            float peak = 0.0f;
            for (int b = 0; b < 40; ++b)
            {
                core.render(ch, 2, 441, none, nullptr);
                for (float x : l) peak = std::max(peak, std::abs(x));
            }
            return peak;
        };
        CHECK(peakWith(false, true, true) < 1.0e-6f);          // only the silenced lane plays: nothing is heard
        CHECK(peakWith(true, false, true) > 0.01f);            // lane 0 unaffected
    }
    // A take lane with its own pan / effects: heard on its own engines, the other lane follows the track.
    {
        auto peaks = [](bool lane0, bool lane1, bool ownPan, bool ownFxEmpty, float& pl, float& pr)
        {
            engine::Core core;
            core.prepare(44100.0);
            auto song = std::make_shared<Song>();
            song->bpm = 120.0; song->tracks.resize(1);
            Note note; note.start = 0; note.length = 2; note.pitch = 60; note.velocity = 0.8f;
            for (int lane = 0; lane < 2; ++lane)
            {
                if ((lane == 0 && !lane0) || (lane == 1 && !lane1)) continue;
                Clip c; c.start = 0; c.length = 4; c.lane = lane; c.notes.push_back(note);
                song->tracks[0].clips.push_back(c);
            }
            if (ownPan) { auto& ls = laneSettingsFor(song->tracks[0], 1); ls.ownPan = true; ls.pan = -1.0f; }
            if (ownFxEmpty) { auto& ls = laneSettingsFor(song->tracks[0], 1); ls.ownFx = true; }
            core.setSong(song);
            core.applyEffects(*song);
            core.setInstrument(0, Instrument::synth);
            core.setMetronome(false);
            core.setPlaying(true);
            std::vector<float> l(441), r(441);
            float* ch[2] = { l.data(), r.data() };
            std::vector<engine::MidiEvent> none;
            pl = pr = 0.0f;
            for (int b = 0; b < 40; ++b)
            {
                core.render(ch, 2, 441, none, nullptr);
                for (float x : l) pl = std::max(pl, std::abs(x));
                for (float x : r) pr = std::max(pr, std::abs(x));
            }
        };
        float pl, pr;
        peaks(false, true, true, false, pl, pr);
        CHECK(pl > 0.01f && pr < 1.0e-6f);                 // lane 1 panned hard left: nothing on the right
        peaks(true, false, true, false, pl, pr);
        CHECK(pl > 0.01f && pr > 0.01f);                   // lane 0 follows the track (centre)
        peaks(false, true, false, true, pl, pr);
        CHECK(pl > 0.01f && pr > 0.01f);                   // own (empty) effects: the dry lane still plays
    }
    // Faders glide instead of jumping (a jump once per block crackles while dragging) and still arrive.
    {
        float level = 0.0f, biggest = 0.0f;
        for (int b = 0; b < 100; ++b)
        {
            const float next = engine::glide(level, 1.0f, 64, 44100.0);
            biggest = std::max(biggest, next - level);
            level = next;
        }
        CHECK(biggest < 0.12f && level > 0.999f);
    }
    // A take lane's own fader: real level on its own engines; by note velocity where the lane has none.
    {
        auto peak = [](float volume)
        {
            engine::Core core;
            core.prepare(44100.0);
            auto song = std::make_shared<Song>();
            song->bpm = 120.0; song->tracks.resize(1);
            Note note; note.start = 0; note.length = 2; note.pitch = 60; note.velocity = 0.8f;
            Clip c; c.start = 0; c.length = 4; c.lane = 1; c.notes.push_back(note);
            song->tracks[0].clips.push_back(c);
            laneSettingsFor(song->tracks[0], 1).volume = volume;
            core.setSong(song);
            core.applyEffects(*song);
            core.setInstrument(0, Instrument::synth);
            core.setMetronome(false);
            core.setPlaying(true);
            std::vector<float> l(441), r(441);
            float* ch[2] = { l.data(), r.data() };
            std::vector<engine::MidiEvent> none;
            float p = 0.0f;
            for (int b = 0; b < 40; ++b)
            {
                core.render(ch, 2, 441, none, nullptr);
                for (float x : l) p = std::max(p, std::abs(x));
            }
            return p;
        };
        const float full = peak(1.0f), half = peak(0.5f);
        CHECK(half > 0.3f * full && half < 0.7f * full);
        CHECK(peak(0.0f) < 1.0e-6f);

        Song s; s.tracks.resize(1);
        Note note; note.start = 0; note.length = 1; note.pitch = 60; note.velocity = 1.0f;
        Clip c; c.start = 0; c.length = 4; c.notes.push_back(note);
        s.tracks[0].clips.push_back(c);
        laneSettingsFor(s.tracks[0], 0).volume = 0.5f;
        std::vector<engine::MidiEvent> out;
        engine::scheduleTrack(s, 0, engine::PlaybackFilter(), 0.0, 0.5, 22050.0, 11025, false, out, ~0u, true);
        CHECK(out.size() == 1 && out[0].isNoteOn() && out[0].velocity() == 64);
    }
    {   // the lane that becomes lane 1 has no fader, so it must not keep a lowered level
        Song s; s.tracks.resize(1);
        s.tracks[0].minLanes = 3;
        laneSettingsFor(s.tracks[0], 1).volume = 0.25f;
        laneSettingsFor(s.tracks[0], 1).muted = true;
        laneSettingsFor(s.tracks[0], 2).volume = 0.5f;
        CHECK(SongEdit::deleteLane(s, 0, 0));
        CHECK(laneSettingsOf(s.tracks[0], 0).volume == 1.0f && laneSettingsOf(s.tracks[0], 0).muted);
        CHECK(laneSettingsOf(s.tracks[0], 1).volume == 0.5f);
    }
    // A single clip with sound settings of its own (clip override): own engine slot, the other clips follow the track.
    {
        auto run = [](bool overridePan, bool secondClipOnly, float& pl, float& pr)
        {
            engine::Core core;
            core.prepare(44100.0);
            auto song = std::make_shared<Song>();
            song->bpm = 120.0; song->tracks.resize(1);
            Note note; note.start = 0; note.length = 2; note.pitch = 60; note.velocity = 0.8f;
            Clip a; a.start = 0; a.length = 4; a.notes.push_back(note);
            Clip b; b.start = 8; b.length = 4; b.notes.push_back(note);
            if (overridePan) { a.over.ownPan = true; a.over.pan = -1.0f; }
            if (!secondClipOnly) song->tracks[0].clips.push_back(a);
            song->tracks[0].clips.push_back(b);
            CHECK(clipOverrides(a) == overridePan);
            core.setSong(song);
            core.applyEffects(*song);
            core.setInstrument(0, Instrument::synth);
            core.setMetronome(false);
            core.setPlaying(true);
            std::vector<float> l(441), r(441);
            float* ch[2] = { l.data(), r.data() };
            std::vector<engine::MidiEvent> none;
            pl = pr = 0.0f;
            for (int b2 = 0; b2 < 40; ++b2)   // 0.4 s: only the first clip sounds
            {
                core.render(ch, 2, 441, none, nullptr);
                for (float x : l) pl = std::max(pl, std::abs(x));
                for (float x : r) pr = std::max(pr, std::abs(x));
            }
        };
        float pl, pr;
        run(true, false, pl, pr);
        CHECK(pl > 0.01f && pr < 1.0e-6f);   // the clip with its own pan: hard left
        run(false, false, pl, pr);
        CHECK(pl > 0.01f && pr > 0.01f);     // without the override: centre
        {
            Track t; t.clips.resize(1);
            t.clips[0].over.ownFx = true;
            EffectSlot e; e.type = EffectType::reverb; t.clips[0].over.effects.push_back(e);
            CHECK(clipOverrides(t.clips[0]) && slotCfg(t, laneSlots).ownFx && slotCfg(t, laneSlots).effects->size() == 1);
        }
    }
    {
        Track t; t.clips.resize(3);
        t.clips[1].over.ownPan = true; t.clips[2].lane = 1; t.clips[2].over.ownArp = true;
        CHECK(clipSlot(t, 0) == 0 && clipSlot(t, 1) == laneSlots && clipSlot(t, 2) == laneSlots + 1);
        CHECK(clipOfSlot(t, laneSlots + 1) == &t.clips[2] && slotLane(t, laneSlots + 1) == 1);
        const auto cfg = slotCfg(t, laneSlots);
        CHECK(cfg.ownPan && !cfg.ownArp);
    }
    // Removing a bar: clips inside go away, clips across it are cut, everything after moves left.
    {
        Song s; s.tracks.resize(1);
        const double bar = s.barBeats();
        Clip a; a.start = 0; a.length = bar * 3; { Note n; n.start = 0.0; n.length = 1.0; a.notes.push_back(n); Note m; m.start = bar * 2.0; m.length = 1.0; a.notes.push_back(m); }
        Clip b; b.start = bar * 4; b.length = bar; { Note n; n.start = 0.0; n.length = 1.0; b.notes.push_back(n); }
        s.tracks[0].clips = { a, b };
        s.markers.push_back({ bar * 3, "x" });
        CHECK(SongEdit::removeRange(s, bar, bar * 2));           // bar 2 goes
        double total = 0.0;
        for (const auto& c : s.tracks[0].clips) total += c.length;
        CHECK(std::abs(total - bar * 3) < 1.0e-9);               // 4 bars of clips minus the removed bar
        double lastStart = 0.0;
        for (const auto& c : s.tracks[0].clips) lastStart = std::max(lastStart, c.start);
        CHECK(lastStart == bar * 3);                             // the later clip moved left by one bar
        CHECK(s.markers[0].beat == bar * 2);
    }
    // The extra sounds all make a finite, audible tone.
    for (Instrument inst : { Instrument::reeseBass, Instrument::fmBass, Instrument::moogBass, Instrument::wobbleBass, Instrument::rumbleBass, Instrument::pluckBass,
                             Instrument::clarinet, Instrument::oboe, Instrument::bassoon, Instrument::saxophone, Instrument::trumpet, Instrument::trombone,
                             Instrument::frenchHorn, Instrument::recorder, Instrument::panFlute,
                             Instrument::xylophone, Instrument::woodBlock, Instrument::templeBlock, Instrument::logDrum, Instrument::claves,
                             Instrument::neonBrass, Instrument::syncLead, Instrument::chromeBass, Instrument::hologram, Instrument::megacity,
                             Instrument::airRaid, Instrument::brokenRadio, Instrument::doomBell, Instrument::ironClang, Instrument::reactorHum,
                             Instrument::analogBrass, Instrument::brassStab, Instrument::braam, Instrument::softBrass, Instrument::laserBrass,
                             Instrument::theremin, Instrument::ghostChoir, Instrument::hauntedBox, Instrument::whispers, Instrument::glassHarmonica, Instrument::paChime })
    {
        engine::Core core;
        core.prepare(44100.0);
        auto song = std::make_shared<Song>();
        song->bpm = 120.0; song->tracks.resize(1);
        Note note; note.start = 0; note.length = 2; note.pitch = 36; note.velocity = 0.9f;
        Clip c; c.start = 0; c.length = 4; c.notes.push_back(note);
        song->tracks[0].clips.push_back(c);
        song->tracks[0].instrument = inst;
        core.setSong(song);
        core.applySettings(*song);
        core.setMetronome(false);
        core.setPlaying(true);
        std::vector<float> l(441), r(441);
        float* ch[2] = { l.data(), r.data() };
        std::vector<engine::MidiEvent> none;
        float peak = 0.0f; bool finite = true;
        for (int b = 0; b < 60; ++b)
        {
            core.render(ch, 2, 441, none, nullptr);
            for (float x : l) { peak = std::max(peak, std::abs(x)); finite = finite && std::isfinite(x); }
        }
        CHECK(finite && peak > 0.02f && peak < 2.0f);
    }
    // No instrument blows up at a low sample rate, at the ends of the keyboard and with the tone fully open.
    for (double rate : { 22050.0, 8000.0 })
    for (int id = (int) (rate < 22050.0 ? Instrument::theremin : Instrument::bass); id <= (int) lastInstrument; ++id)   // (8 kHz: the eerie sounds)
    {
        engine::SynthParams p; p.cutoff = 1.0f; p.resonance = 1.0f;
        engine::ToneEngine tone; tone.setKind((Instrument) id); tone.setParams(&p); tone.prepare(rate);
        std::vector<float> l(11025, 0.0f), r(11025, 0.0f);
        engine::AudioView v; v.numChannels = 2; v.numSamples = 11025; v.channel[0] = l.data(); v.channel[1] = r.data();
        tone.render(v, { engine::MidiEvent::noteOn(1, 0, 100, 0), engine::MidiEvent::noteOn(1, 127, 100, 0) }, 0, 11025);
        bool sane = true;
        for (float x : l) sane = sane && std::isfinite(x) && std::abs(x) < 4.0f;
        if (! sane) std::printf("blows up: %s\n", instrumentLabel((Instrument) id));
        CHECK(sane);
    }
    // Loop playback wraps sample-accurately inside a block; recorded events keep counting on over the passes.
    {
        engine::Core core;
        core.prepare(48000.0);
        auto song = std::make_shared<Song>();
        song->bpm = 120.0; song->tracks.resize(1);
        core.setSong(song);
        core.setInstrument(0, Instrument::synth);
        core.setMetronome(false);
        core.setLoop(true, 0.0, 4.0);                       // 4 beats = 96000 samples
        core.setRecording(true);
        core.setPlaying(true);
        std::vector<float> l(700), r(700);
        float* ch[2] = { l.data(), r.data() };
        std::vector<engine::MidiEvent> none, live { engine::MidiEvent::noteOn(1, 64, 90, 450) };
        // 96000 / 700 is not whole: the wrap happens 100 samples into block 137. 141 blocks = 98700 samples = 2700 into pass two.
        for (int b = 0; b < 141; ++b)
            core.render(ch, 2, 700, b == 140 ? live : none, nullptr);
        CHECK(core.getLoopPasses() == 1);
        CHECK(std::abs(core.getPositionBeats() - 2700.0 / 24000.0) < 1e-9);
        std::vector<engine::RecEvent> rec;
        core.drainRecorded(rec);
        CHECK(rec.size() == 1 && rec[0].samplePos == 98450);   // block 140 starts 2000 samples into the loop, +450, + one pass (96000)
        // A block that ends exactly on the loop end wraps at the start of the next one.
        engine::Core c2;
        c2.prepare(48000.0);
        auto s2 = std::make_shared<Song>();
        s2->bpm = 120.0; s2->tracks.resize(1);
        c2.setSong(s2);
        c2.setMetronome(false);
        c2.setLoop(true, 0.0, 4.0);
        c2.setPlaying(true);
        std::vector<float> l2(500), r2(500);
        float* ch2[2] = { l2.data(), r2.data() };
        for (int b = 0; b < 192; ++b) c2.render(ch2, 2, 500, none, nullptr);
        c2.render(ch2, 2, 500, none, nullptr);
        CHECK(std::abs(c2.getPositionBeats() - 500.0 / 24000.0) < 1e-9);
    }
    // LiveQueue: timestamps become sample offsets, spacing is kept, late events play at once.
    {
        engine::LiveQueue q; q.setLatency(0.010);
        q.push(1.000, engine::MidiEvent::noteOn(1, 60, 100, 0));
        q.push(1.0052, engine::MidiEvent::noteOn(1, 62, 100, 0));
        q.push(1.040, engine::MidiEvent::noteOff(1, 60, 0));
        std::vector<engine::MidiEvent> out;
        q.take(1.0, 128, 48000.0, out);   // block covers 1.000 .. 1.00267: both note-ons are still in the future
        CHECK(out.empty() && q.size() == 3);
        q.take(1.010, 128, 48000.0, out);   // 1.010 .. 1.01267: note-on 60 at 1.010 (offset 0), 62 at 1.0152 is later
        CHECK(out.size() == 1 && out[0].note() == 60 && out[0].pos == 0);
        q.take(1.0120, 480, 48000.0, out);   // 1.012 .. 1.022: note 62 at 1.0152 -> offset 0.0032*48000 = 154
        CHECK(out.size() == 1 && out[0].note() == 62 && out[0].pos == 154);
        q.take(1.2, 128, 48000.0, out);   // far later: the pending note-off is late -> offset 0
        CHECK(out.size() == 1 && out[0].isNoteOff() && out[0].pos == 0 && q.size() == 0);
    }
    // Song snapshot: write -> read -> write is lossless, bad data is refused.
    {
        Song s; s.bpm = 133.0; s.masterVolume = 0.7f; s.tracks.resize(3);
        s.tracks[1].instrument = Instrument::acidBass; s.tracks[1].arp.on = true; s.tracks[1].arp.rate = 5; s.tracks[1].pan = -0.4f;
        s.tracks[1].volumeAuto = { { 0.0, 0.5f }, { 8.0, 1.0f } };
        EffectSlot fx; fx.type = EffectType::chorus; fx.p[1] = 0.25f; s.tracks[2].effects.push_back(fx);
        Clip c; c.start = 4; c.length = 8; c.patternLength = 2;
        Note n; n.start = 0.5; n.length = 0.25; n.pitch = 61; n.velocity = 0.6f; c.notes.push_back(n); c.notes.push_back(n);
        c.lane = 1; c.muted = true; c.arp = true; c.notes[1].muted = true;
        c.over.ownPan = true; c.over.pan = 0.3f; c.over.ownFx = true; c.over.effects.push_back(fx);
        s.tracks[0].clips.push_back(c);
        s.tracks[0].laneSet.resize(2);
        s.tracks[0].laneSet[1].muted = true; s.tracks[0].laneSet[1].ownSound = true; s.tracks[0].laneSet[1].cutoff = 0.2f;
        s.tracks[0].laneSet[1].ownArp = true; s.tracks[0].laneSet[1].arp.on = true; s.tracks[0].laneSet[1].arp.pattern = 3;
        s.tracks[0].laneSet[1].ownFx = true; s.tracks[0].laneSet[1].effects.push_back(fx);
        s.tracks[0].laneAuto.resize(2); s.tracks[0].laneAuto[1] = { { 0.0, 0.5f }, { 4.0, 1.0f } };
        s.tracks[2].instrument = Instrument::claves; s.timeSigNum = 6; s.timeSigDen = 8;
        std::vector<double> a, b;
        s.tracks[0].patch.glide = 0.25f;
        s.tracks[0].patch.osc2Detune = 0.75f;
        s.tracks[0].patch.extraFor = (int) Instrument::wind; s.tracks[0].patch.extra[2] = 0.25f;
        engine::snapshot::write(s, a);
        Song back;
        CHECK(engine::snapshot::read(a.data(), a.size(), back));
        CHECK(back.tracks[0].patch.glide == 0.25f && back.tracks[0].patch.osc2Detune == 0.75f);
        CHECK(back.tracks[0].patch.extraFor == (int) Instrument::wind && back.tracks[0].patch.extra[2] == 0.25f && back.tracks[0].patch.extra[0] == -1.0f);
        engine::snapshot::write(back, b);
        CHECK(a == b && back.tracks.size() == 3 && back.tracks[0].clips[0].notes.size() == 2 && back.tracks[1].instrument == Instrument::acidBass);
        CHECK(back.tracks[2].instrument == Instrument::claves && back.timeSigNum == 6 && back.timeSigDen == 8);
        {
            const auto& bc = back.tracks[0].clips[0];
            CHECK(bc.lane == 1 && bc.muted && bc.arp && bc.notes[1].muted && !bc.notes[0].muted && bc.over.ownPan && bc.over.pan == 0.3f && bc.over.ownFx && bc.over.effects.size() == 1);
            const auto& bl = back.tracks[0].laneSet;
            CHECK(bl.size() == 2 && bl[1].muted && bl[1].ownSound && bl[1].cutoff == 0.2f && bl[1].ownArp && bl[1].arp.pattern == 3 && bl[1].ownFx && bl[1].effects.size() == 1);
            CHECK(back.tracks[0].laneAuto.size() == 2 && back.tracks[0].laneAuto[1].size() == 2 && back.tracks[0].laneAuto[1][1].value == 1.0f);
        }
        Song emptySong, emptyBack; std::vector<double> e1, e2;   // a default song: one empty track
        engine::snapshot::write(emptySong, e1);
        CHECK(engine::snapshot::read(e1.data(), e1.size(), emptyBack) && emptyBack.tracks.size() == 1);
        engine::snapshot::write(emptyBack, e2);
        CHECK(e1 == e2);
        Song untouched; untouched.bpm = 77.0;
        CHECK(!engine::snapshot::read(a.data(), a.size() - 1, untouched) && untouched.bpm == 77.0);   // truncated
        auto bad = a; bad[0] = 1.0;
        CHECK(!engine::snapshot::read(bad.data(), bad.size(), untouched));   // unknown (old) version
        bad = a; bad[5] = 1.0e9;
        CHECK(!engine::snapshot::read(bad.data(), bad.size(), untouched));   // absurd track count
    }
    {   // split keeps the clip's settings; stretch scales notes and clip
        Song s = twoTracks();
        Clip c = mk(0, 8);
        c.name = "Intro"; c.arp = true; c.muted = true; c.over.ownPan = true; c.over.pan = 0.4f;
        c.notes.push_back(note(1, 1, 60)); c.notes[0].muted = true;
        s.tracks[0].clips = { c };
        CHECK(SongEdit::splitClip(s, 0, 0, 4.0));
        const auto& L = s.tracks[0].clips[0]; const auto& R = s.tracks[0].clips[1];
        CHECK(L.name == "Intro" && R.name.empty() && L.arp && R.arp && L.muted && R.muted && L.over.ownPan && R.over.ownPan && R.over.pan == 0.4f);
        CHECK(L.notes.size() == 1 && L.notes[0].muted);
        Song t = twoTracks();
        t.tracks[0].clips = { mk(0, 4), mk(12, 4) };
        t.tracks[0].clips[0].notes.push_back(note(1, 0.5, 60));
        CHECK(SongEdit::stretchClip(t, 0, 0, 2.0) && t.tracks[0].clips[0].length == 8.0 && t.tracks[0].clips[0].notes[0].start == 2.0 && t.tracks[0].clips[0].notes[0].length == 1.0);
        CHECK(!SongEdit::stretchClip(t, 0, 0, 3.0));   // would run into the clip at 12
        CHECK(SongEdit::stretchClip(t, 0, 0, 0.5) && t.tracks[0].clips[0].length == 4.0);
        CHECK(SongEdit::stretchClip(t, 0, 0, 0.25) && t.tracks[0].clips[0].length == 4.0);   // never below one bar
    }
    {   // a clip ending inside a bar (a cut take) only grows when a note ends past it: whole bars, never into the next clip
        std::vector<Clip> take { mk(0, 6), mk(12, 4) };
        SongEdit::growClip(take, 0, 3.0, 4.0);
        SongEdit::growClip(take, 0, 6.0, 4.0);
        CHECK(take[0].length == 6.0);
        SongEdit::growClip(take, 0, 7.0, 4.0);
        CHECK(take[0].length == 8.0);
        SongEdit::growClip(take, 0, 20.0, 4.0);
        CHECK(take[0].length == 12.0);   // the next clip is in the way
        take[1].patternLength = 4.0;
        SongEdit::growClip(take, 1, 20.0, 4.0);
        CHECK(take[1].length == 4.0);    // looped clips keep their length
    }
    {   // section markers and repeat section
        Song s = twoTracks();
        s.tracks[0].clips = { mk(0, 8), mk(8, 8) };
        s.tracks[0].clips[0].notes.push_back(note(0, 1, 60));
        s.tracks[1].clips = { mk(4, 8) };   // crosses the section border at 8
        s.tracks[0].volumeAuto = { { 2.0, 0.5f }, { 9.0, 1.0f } };
        CHECK(SongEdit::addMarker(s, 8.1, "Verse") == 0 && s.markers[0].beat == 8.0);
        CHECK(SongEdit::addMarker(s, 0, "Intro") == 0 && s.markers[1].name == "Verse");   // sorted
        CHECK(SongEdit::addMarker(s, 8, "Chorus") == 1 && s.markers.size() == 2);          // same beat: renamed
        double a = 0, b = 0;
        CHECK(SongEdit::sectionAt(s, 3.0, a, b) && a == 0.0 && b == 8.0);
        CHECK(SongEdit::sectionAt(s, 9.0, a, b) && a == 8.0 && b == 16.0);   // last section ends at the last clip
        CHECK(SongEdit::repeatSection(s, 0, 8, 2));
        CHECK(s.markers.size() == 4 && s.markers[1].beat == 8.0 && s.markers[1].name == "Intro" && s.markers[3].beat == 24.0 && s.markers[3].name == "Chorus");
        CHECK(s.tracks[0].clips.size() == 4);                                  // two shifted, two copies
        CHECK(s.tracks[0].clips[0].start == 0.0 && s.tracks[0].clips[1].start == 24.0 && s.tracks[0].clips[2].start == 8.0 && s.tracks[0].clips[3].start == 16.0);
        CHECK(s.tracks[0].clips[2].notes.size() == 1);
        CHECK(s.tracks[1].clips.size() == 4);                                  // the clip over the border was cut in two, inner half copied twice
        CHECK(s.tracks[0].volumeAuto.size() == 4 && s.tracks[0].volumeAuto[3].beat == 25.0);
        CHECK(!SongEdit::repeatSection(s, 0, 0.5, 1) && !SongEdit::repeatSection(s, 0, 8, 0));
        CHECK(SongEdit::moveMarker(s, 0, 4.0) == 0 && s.markers[0].beat == 4.0);
        CHECK(SongEdit::moveMarker(s, 0, 8.0) == -1);   // taken
        CHECK(SongEdit::deleteMarker(s, 0) && s.markers.size() == 3);
    }
    {
        // Clips edited together: notes are shown at song positions, move between the clips and go back on commit.
        Song s;
        s.tracks.resize(1);
        Clip a, b;
        a.start = 0.0; a.length = 4.0; b.start = 4.0; b.length = 4.0;
        Note n; n.start = 1.0; a.notes.push_back(n);
        n.start = 0.5; b.notes.push_back(n);
        s.tracks[0].clips = { a, b };
        ClipGroup g;
        CHECK(!g.build(s, { { 0, 0 } }));
        CHECK(g.build(s, { { 0, 0 }, { 0, 1 } }));
        CHECK(g.merged.start == 0.0 && g.merged.length == 8.0 && g.merged.notes.size() == 2);
        CHECK(g.merged.notes[1].start == 4.5);
        g.merged.notes[0].start = 5.0;     // dragged from clip 1 into clip 2
        Note extra; extra.start = 2.0; g.merged.notes.push_back(extra);   // new note (no source)
        g.commit(s);
        CHECK(s.tracks[0].clips[0].notes.size() == 1 && s.tracks[0].clips[0].notes[0].start == 2.0);
        CHECK(s.tracks[0].clips[1].notes.size() == 2 && s.tracks[0].clips[1].notes[0].start == 1.0);
    }

    {
        Song s;
        s.tracks.resize(1);
        Clip a, b, c;
        a.start = 0.0; a.length = 4.0; b.start = 8.0; b.length = 4.0; c.start = 4.0; c.length = 4.0;
        Note n; n.start = 1.0; a.notes.push_back(n); n.start = 2.0; b.notes.push_back(n);
        s.tracks[0].clips = { b, a, c };
        CHECK(!SongEdit::canCombine(s, { { 0, 0 } }));
        const auto r = SongEdit::combineClips(s, { { 0, 0 }, { 0, 1 } });
        CHECK(r.ok && s.tracks[0].clips.size() == 2);
        const auto& j = s.tracks[0].clips[(size_t) r.clip];
        CHECK(j.start == 0.0 && j.length == 12.0 && j.notes.size() == 2 && j.notes[0].start == 1.0 && j.notes[1].start == 10.0);
    }

    {
        Song s;
        s.tracks.resize(1);
        Clip a, b;
        a.start = 4.0; a.length = 4.0; a.lane = 0;
        b.start = 4.0; b.length = 4.0; b.lane = 1;
        s.tracks[0].clips = { a, b };
        const auto placed = SongEdit::pasteClips(s, { { 0, a }, { 0, b } }, 4.0);   // wanted on top of the originals: lands right behind them
        CHECK(placed.size() == 2 && s.tracks[0].clips.size() == 4);
        CHECK(s.tracks[0].clips[2].start == 8.0 && s.tracks[0].clips[2].lane == 0 && s.tracks[0].clips[3].start == 8.0 && s.tracks[0].clips[3].lane == 1);
    }

    {
        // moveClipsTo: several clips to another track / lane together
        Song s;
        s.tracks.resize(3);
        Clip a, b;
        a.start = 0.0; a.length = 4.0; b.start = 4.0; b.length = 4.0;
        s.tracks[0].clips = { a, b };
        auto placed = SongEdit::moveClipsTo(s, { { 0, 0 }, { 0, 1 } }, 0.0, 2, 0);
        CHECK(placed.size() == 2 && s.tracks[0].clips.empty() && s.tracks[2].clips.size() == 2);
        CHECK(placed[0].first == 2 && s.tracks[2].clips[(size_t) placed[0].second].start == 0.0 && s.tracks[2].clips[(size_t) placed[1].second].start == 4.0);
        CHECK(SongEdit::moveClipsTo(s, { { 2, 0 }, { 2, 1 } }, 0.0, 1, 0).empty());      // would leave the tracks
        CHECK(SongEdit::moveClipsTo(s, { { 2, 0 }, { 2, 1 } }, 0.0, 0, -1).empty());     // above the first lane
        placed = SongEdit::moveClipsTo(s, { { 2, 0 }, { 2, 1 } }, -9.0, 0, 1);
        CHECK(placed.size() == 2 && s.tracks[2].clips[0].lane == 1 && s.tracks[2].clips[1].lane == 1 && s.tracks[2].clips[0].start + s.tracks[2].clips[1].start == 4.0);
    }

    {
        // sections: only when every clip in the area is highlighted
        Song s;
        s.tracks.resize(3);
        Clip c; c.length = 4;
        c.start = 0; s.tracks[0].clips.push_back(c);          // 0:0
        c.start = 4; s.tracks[0].clips.push_back(c);          // 0:1
        c.start = 0; s.tracks[1].clips.push_back(c);          // 1:0
        c.start = 8; s.tracks[2].clips.push_back(c);          // 2:0 (outside)
        Section area;
        CHECK(SongEdit::sectionArea(s, { { 0, 0 }, { 0, 1 }, { 1, 0 } }, area) && area.start == 0.0 && area.end == 8.0 && area.firstTrack == 0 && area.lastTrack == 1);
        CHECK(!SongEdit::sectionArea(s, { { 0, 1 }, { 1, 0 } }, area));      // 0:0 lies inside the area but is left out
        CHECK(SongEdit::createSection(s, { { 0, 0 }, { 0, 1 }, { 1, 0 } }) == 0 && s.sections[0].name == "A");
        CHECK(SongEdit::createSection(s, { { 2, 0 } }) == 1 && s.sections[1].name == "B");
        CHECK((int) SongEdit::clipsInSection(s, s.sections[0]).size() == 3);
        CHECK(SongEdit::sectionOfClips(s, { { 1, 0 }, { 0, 1 }, { 0, 0 } }) == 0 && SongEdit::sectionOfClips(s, { { 2, 0 } }) == 1);
        CHECK(SongEdit::sectionOfClips(s, { { 0, 0 } }) == -1 && SongEdit::sectionOfClips(s, {}) == -1);
        SongEdit::removeTrack(s, 0);                                           // the tracks below move up, the section shrinks
        CHECK(s.sections.size() == 2 && s.sections[0].firstTrack == 0 && s.sections[0].lastTrack == 0 && s.sections[1].firstTrack == 1);
        CHECK(SongEdit::moveSection(s, 0, 8.0) && s.sections[0].start == 8.0 && s.sections[0].end == 16.0);   // clips follow
        CHECK(s.tracks[0].clips[0].start == 8.0 && s.tracks[1].clips[0].start == 8.0);   // (the second track's clip was already at 8 and not in it)
        {
            Song d = s;
            const int n = SongEdit::duplicateSection(d, 0);
            CHECK(n == 2 && d.sections[2].name == "C" && d.sections[2].start == d.sections[0].end);
            CHECK(d.tracks[0].clips.size() == s.tracks[0].clips.size() + 1);
        }
        CHECK(SongEdit::moveSection(s, 0, -100.0) && s.sections[0].start == 0.0);                                   // stops at the song start
        CHECK(SongEdit::deleteSection(s, 0) && s.sections.size() == 1);
    }

    // Novation Play: only the first track that uses it gets a copy
    {
        const std::string play = "VST3-Play-8e17d52a-102d974f";
        CHECK(SongEdit::isNovationPlay(play) && !SongEdit::isNovationPlay("VST3-Helm-cf44cd20-ab0f4347") && !SongEdit::isNovationPlay(""));
        Song s;
        s.tracks.resize(3);
        CHECK(SongEdit::playTrack(s) == -1);
        for (int t : { 1, 2 }) { s.tracks[(size_t) t].instrument = Instrument::vst; s.tracks[(size_t) t].vstId = play; }
        CHECK(SongEdit::playTrack(s) == 1);
    }

    // A new track takes over the instrument and sound, not the level or effects; Novation Play is not doubled
    {
        Song s;
        s.tracks.resize(2);
        s.tracks[0].instrument = Instrument::drums;
        s.tracks[0].cutoff = 0.3f;
        s.tracks[0].volume = 0.2f;
        SongEdit::copyInstrument(s, 0, 1);
        CHECK(s.tracks[1].instrument == Instrument::drums && s.tracks[1].cutoff == 0.3f && s.tracks[1].volume == 0.8f);
        s.tracks[0].instrument = Instrument::vst;
        s.tracks[0].vstId = "VST3-Play-8e17d52a-102d974f";
        SongEdit::copyInstrument(s, 0, 1);
        CHECK(s.tracks[1].instrument == Instrument::drums && s.tracks[1].vstId.empty());
    }

    // Copy / paste sound: a whole track takes everything, a lane everything but the instrument; clips and names stay
    {
        Song s;
        s.tracks.resize(2);
        s.tracks[0].instrument = Instrument::drums;
        s.tracks[0].volume = 0.4f;
        s.tracks[0].pan = -0.5f;
        s.tracks[1].name = "Keep";
        s.tracks[1].clips.resize(1);
        const auto sound = SongEdit::copySound(s, 0, -1);
        CHECK(!SongEdit::pasteSound(s, sound, 1, 0));   // a lane keeps its track's instrument
        CHECK(s.tracks[1].instrument == Instrument::synth && laneSettingsOf(s.tracks[1], 0).ownSound);
        CHECK(SongEdit::pasteSound(s, sound, 1, -1));
        CHECK(s.tracks[1].instrument == Instrument::drums && s.tracks[1].volume == 0.4f && s.tracks[1].pan == -0.5f);
        CHECK(s.tracks[1].name == "Keep" && s.tracks[1].clips.size() == 1);
    }

    // Paste at the held bar: what is in the way moves behind the new clip (and pushes on), the rest stays
    {
        Song s;
        s.tracks.resize(1);
        auto add = [&](double start, double length, int lane) { Clip c; c.start = start; c.length = length; c.lane = lane; s.tracks[0].clips.push_back(c); };
        add(0.0, 4.0, 0);    // before: stays
        add(6.0, 4.0, 0);    // covers the spot: moves behind the new clip
        add(11.0, 2.0, 0);   // then in the way of that one
        add(30.0, 4.0, 0);   // far enough: stays
        add(8.0, 4.0, 1);    // another lane: stays
        Clip in;
        in.start = 8.0;
        in.length = 4.0;
        SongEdit::makeRoom(s, { { 0, in } });
        const auto& c = s.tracks[0].clips;
        CHECK(c[0].start == 0.0 && c[1].start == 12.0 && c[2].start == 16.0 && c[3].start == 30.0 && c[4].start == 8.0);
    }

    // A dragged group stops where one of its clips touches a clip that is not part of it
    {
        Song s;
        s.tracks.resize(1);
        auto add = [&](double start, double length, int lane) { Clip c; c.start = start; c.length = length; c.lane = lane; s.tracks[0].clips.push_back(c); };
        add(0.0, 4.0, 0);
        add(10.0, 4.0, 0);   // selected
        add(16.0, 4.0, 0);   // selected
        add(24.0, 4.0, 0);
        const std::vector<std::pair<int, int>> sel { { 0, 1 }, { 0, 2 } };
        CHECK(SongEdit::stopAtClips(s, sel, -9.0) == -6.0);
        CHECK(SongEdit::stopAtClips(s, sel, -2.0) == -2.0);
        CHECK(SongEdit::stopAtClips(s, sel, 9.0) == 4.0);
    }

    // The knob panel's extras change the sound, and only when turned up
    {
        auto play = [](engine::Core& core, const Song& s)
        {
            core.prepare(44100.0);
            core.applySettings(s);
            core.setMetronome(false);
            std::vector<float> l(8192, 0.0f), r(8192, 0.0f);
            float* out[] = { l.data(), r.data() };
            const std::vector<engine::MidiEvent> on { { 0, 0x90, 60, 100 } };
            core.render(out, 2, 8192, on, nullptr);
            l.insert(l.end(), r.begin(), r.end());
            return l;
        };
        for (const auto kind : { Instrument::synth, Instrument::bass, Instrument::piano })
        {
            Song s;
            s.tracks.resize(1);
            s.tracks[0].instrument = kind;
            auto sound = [&] { auto core = std::make_unique<engine::Core>(); return play(*core, s); };
            const auto plain = sound();
            float loudest = 0.0f;
            for (const float v : plain) loudest = std::max(loudest, std::abs(v));
            CHECK(loudest > 0.01f);
            s.tracks[0].patch.lfoFreq = 0.9f;   // alone it does nothing: the LFO's amount is off
            CHECK(sound() == plain);
            s.tracks[0].patch.lfoAmt = 0.5f;
            CHECK(sound() != plain);
            s.tracks[0].patch = {};
            s.tracks[0].patch.osc2Level = 0.8f;
            CHECK(sound() != plain);
            s.tracks[0].patch = {};
            s.tracks[0].patch.detune = 0.5f;
            s.tracks[0].patch.spread = 1.0f;
            const auto wide = sound();
            CHECK(wide != plain && ! std::equal(wide.begin(), wide.begin() + 8192, wide.begin() + 8192));   // left differs from right
        }
    }

    // Glide leaves a plucked string at the pitch of its own note (the string is tuned when it is struck)
    {
        auto play = [](float glide)
        {
            Song s;
            s.tracks.resize(1);
            s.tracks[0].instrument = Instrument::pluck;
            s.tracks[0].patch.glide = glide;
            auto core = std::make_unique<engine::Core>();
            core->prepare(44100.0);
            core->applySettings(s);
            core->setMetronome(false);
            std::vector<float> l(4096, 0.0f), r(4096, 0.0f);
            float* out[] = { l.data(), r.data() };
            core->render(out, 2, 4096, { { 0, 0x90, 48, 100 }, { 1, 0x80, 48, 0 } }, nullptr);
            std::fill(l.begin(), l.end(), 0.0f);
            std::fill(r.begin(), r.end(), 0.0f);
            core->render(out, 2, 4096, { { 0, 0x90, 72, 100 } }, nullptr);
            return l;
        };
        const auto plain = play(0.0f), glided = play(1.0f);
        float worst = 0.0f;
        for (size_t i = 0; i < plain.size(); ++i)
            worst = std::max(worst, std::abs(plain[i] - glided[i]));
        CHECK(worst < 1.0e-4f);
    }

    {   // every instrument setting changes the sound; left alone (or at its standard) it does not
        for (int id = 0; id <= (int) lastInstrument; ++id)
        {
            engine::extras::Spec specs[numSoundExtras] {};
            const int n = engine::extras::of((Instrument) id, specs);
            if (n == 0)
                continue;
            auto play = [&](int k, float value)
            {
                engine::SynthParams p; p.cutoff = 0.65f;
                if (k >= 0) p.extra[k] = value;
                engine::ToneEngine tone; tone.setKind((Instrument) id); tone.setParams(&p); tone.prepare(44100.0);
                std::vector<float> l(44100, 0.0f), r(44100, 0.0f);
                engine::AudioView v; v.numChannels = 2; v.numSamples = 44100; v.channel[0] = l.data(); v.channel[1] = r.data();
                for (int at = 0; at < 44100; at += 441)   // short blocks, as the app renders: the filters follow their movement
                    tone.render(v, at == 0 ? std::vector<engine::MidiEvent> { engine::MidiEvent::noteOn(1, 60, 100, 0) } : std::vector<engine::MidiEvent> {}, at, 441);
                return l;
            };
            const auto plain = play(-1, 0.0f);
            for (int k = 0; k < n; ++k)
            {
                CHECK(play(k, specs[k].standard) == plain);
                const float other = specs[k].standard < 0.5f ? 1.0f : 0.0f;
                auto changed = play(k, other);
                if (std::string(specs[k].name) == "Smooth" || (k == 0 && (Instrument) id == Instrument::steam))   // (Steam: "Speed" is that of "Pulse"; "Smooth" needs "Random")
                    continue;
                if (changed == plain) std::printf("no effect: %s %s\n", instrumentLabel((Instrument) id), specs[k].name);
                CHECK(changed != plain);
            }
        }
    }

    {   // "Random" moves the volume of a noise by a clearly audible amount
        for (auto kind : { Instrument::whiteNoise, Instrument::pinkNoise, Instrument::brownNoise })
        {
            auto spread = [kind](float random)
            {
                engine::SynthParams p; p.cutoff = 1.0f; p.extra[2] = random;
                engine::ToneEngine tone; tone.setKind(kind); tone.setParams(&p); tone.prepare(44100.0);
                const int total = 44100 * 4;
                std::vector<float> l(total, 0.0f), r(total, 0.0f);
                engine::AudioView v; v.numChannels = 2; v.numSamples = total; v.channel[0] = l.data(); v.channel[1] = r.data();
                tone.render(v, { engine::MidiEvent::noteOn(1, 60, 100, 0) }, 0, total);
                double low = 1.0e9, high = 0.0;
                for (int at = 22050; at + 4410 <= total; at += 4410)   // the loudness of every tenth of a second
                {
                    double sum = 0.0;
                    for (int i = 0; i < 4410; ++i)
                        sum += (double) l[(size_t) (at + i)] * l[(size_t) (at + i)];
                    low = std::min(low, sum); high = std::max(high, sum);
                }
                return 10.0 * std::log10(high / low);   // dB
            };
            std::printf("noise loudness range: %.1f dB without Random, %.1f dB with\n", spread(0.0f), spread(1.0f));
            CHECK(spread(1.0f) > 12.0);
        }
        // "Smooth" all the way up: no tenth of a second is far from the one before it
        engine::SynthParams p; p.cutoff = 1.0f; p.extra[2] = 1.0f; p.extra[4] = 1.0f;
        engine::ToneEngine tone; tone.setKind(Instrument::whiteNoise); tone.setParams(&p); tone.prepare(44100.0);
        const int total = 44100 * 20;
        std::vector<float> l(total, 0.0f), r(total, 0.0f);
        engine::AudioView v; v.numChannels = 2; v.numSamples = total; v.channel[0] = l.data(); v.channel[1] = r.data();
        tone.render(v, { engine::MidiEvent::noteOn(1, 60, 100, 0) }, 0, total);
        double before = 0.0, jump = 0.0;
        for (int at = 22050; at + 4410 <= total; at += 4410)
        {
            double sum = 0.0;
            for (int i = 0; i < 4410; ++i)
                sum += (double) l[(size_t) (at + i)] * l[(size_t) (at + i)];
            const double db = 10.0 * std::log10(sum);
            if (at > 22050)
                jump = std::max(jump, std::abs(db - before));
            before = db;
        }
        std::printf("fully smooth: at most %.1f dB from one tenth of a second to the next\n", jump);
        CHECK(jump < 4.0);
    }

    std::printf(failures == 0 ? "ALL TESTS PASSED\n" : "%d FAILURES\n", failures);
    return failures == 0 ? 0 : 1;
}
