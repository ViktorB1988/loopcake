#include "SongSnapshot.h"
#include <algorithm>

namespace engine::snapshot
{
    void write(const Song& song, std::vector<double>& out)
    {
        out.clear();
        out.push_back(version);
        out.push_back(song.bpm);
        out.push_back((double) song.masterVolume);
        out.push_back((double) std::min((int) song.tracks.size(), maxTracks));
        int written = 0;
        for (const auto& t : song.tracks)
        {
            if (written++ >= maxTracks)
                break;
            for (double v : { (double) (int) t.instrument, (double) t.cutoff, (double) t.resonance, (double) t.volume, (double) t.pan, t.mute ? 1.0 : 0.0,
                              t.env.custom ? 1.0 : 0.0, (double) t.env.attack, (double) t.env.decay, (double) t.env.sustain, (double) t.env.release,
                              t.arp.on ? 1.0 : 0.0, (double) t.arp.pattern, (double) t.arp.rate, (double) t.arp.octaves, (double) t.arp.gate })
                out.push_back(v);

            out.push_back((double) t.effects.size());
            for (const auto& e : t.effects)
                for (double v : { (double) (int) e.type, e.bypass ? 1.0 : 0.0, (double) e.p[0], (double) e.p[1], (double) e.p[2] })
                    out.push_back(v);

            out.push_back((double) t.volumeAuto.size());
            for (const auto& p : t.volumeAuto) { out.push_back(p.beat); out.push_back((double) p.value); }

            out.push_back((double) t.clips.size());
            for (const auto& c : t.clips)
            {
                out.push_back(c.start); out.push_back(c.length); out.push_back(c.patternLength); out.push_back((double) c.notes.size());
                for (const auto& n : c.notes)
                {
                    out.push_back(n.start); out.push_back(n.length); out.push_back((double) n.pitch); out.push_back((double) n.velocity);
                }
            }
        }
    }

    namespace
    {
        struct Reader
        {
            const double* d; std::size_t n, i = 0; bool ok = true;

            double next() { if (i >= n) { ok = false; return 0.0; } return d[i++]; }
            // A count that must fit in the remaining data when each item needs at least `stride` values.
            int count(std::size_t stride)
            {
                const double v = next();
                if (!ok || !(v >= 0.0) || v != (double) (long long) v || (double) stride * v > (double) (n - i)) { ok = false; return 0; }
                return (int) v;
            }
            int index(int lo, int hi) { const double v = next(); return std::clamp((int) v, lo, hi); }
        };
    }

    bool read(const double* data, std::size_t count, Song& song)
    {
        Reader r { data, count };
        if (r.next() != version)
            return false;

        Song s;
        s.bpm = r.next();
        if (!(s.bpm > 0.0)) s.bpm = 120.0;
        s.masterVolume = (float) r.next();
        const int numTracks = r.count(19);   // an empty track still takes 19 values
        if (!r.ok || numTracks > maxTracks)
            return false;

        s.tracks.clear();
        for (int ti = 0; ti < numTracks && r.ok; ++ti)
        {
            Track t;
            t.instrument = (Instrument) r.index(0, (int) Instrument::crackle);
            t.cutoff = (float) r.next(); t.resonance = (float) r.next(); t.volume = (float) r.next(); t.pan = (float) r.next();
            t.mute = r.next() != 0.0;
            t.env.custom = r.next() != 0.0;
            t.env.attack = (float) r.next(); t.env.decay = (float) r.next(); t.env.sustain = (float) r.next(); t.env.release = (float) r.next();
            t.arp.on = r.next() != 0.0;
            t.arp.pattern = r.index(0, arpNumPatterns - 1);
            t.arp.rate = r.index(0, arpNumRates - 1);
            t.arp.octaves = r.index(1, 3);
            t.arp.gate = (float) r.next();

            const int ne = r.count(5);
            for (int k = 0; k < ne && r.ok; ++k)
            {
                EffectSlot e;
                e.type = (EffectType) r.index(0, (int) EffectType::vst);
                e.bypass = r.next() != 0.0;
                for (float& p : e.p) p = (float) r.next();
                t.effects.push_back(e);
            }

            const int na = r.count(2);
            for (int k = 0; k < na && r.ok; ++k)
            {
                AutoPoint p;
                p.beat = r.next(); p.value = (float) r.next();
                t.volumeAuto.push_back(p);
            }

            const int nc = r.count(4);
            for (int k = 0; k < nc && r.ok; ++k)
            {
                Clip c;
                c.start = r.next(); c.length = r.next(); c.patternLength = r.next();
                const int nn = r.count(4);
                c.notes.reserve((size_t) nn);
                for (int m = 0; m < nn && r.ok; ++m)
                {
                    Note n;
                    n.start = r.next(); n.length = r.next(); n.pitch = r.index(0, 127); n.velocity = (float) r.next();
                    c.notes.push_back(n);
                }
                t.clips.push_back(std::move(c));
            }
            s.tracks.push_back(std::move(t));
        }

        if (!r.ok)
            return false;
        if (s.tracks.empty())
            s.tracks.resize(1);
        song = std::move(s);
        return true;
    }
}
