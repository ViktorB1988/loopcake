#include "SongSnapshot.h"
#include <algorithm>

namespace engine::snapshot
{
    namespace
    {
        constexpr std::size_t laneBlockMin = 20;   // values of a lane block without its effects

        void pushEffects(const std::vector<EffectSlot>& effects, std::vector<double>& out)
        {
            out.push_back((double) effects.size());
            for (const auto& e : effects)
                for (double v : { (double) (int) e.type, e.bypass ? 1.0 : 0.0, (double) e.p[0], (double) e.p[1], (double) e.p[2] })
                    out.push_back(v);
        }

        void pushLane(const LaneSettings& ls, std::vector<double>& out)
        {
            for (double v : { ls.muted ? 1.0 : 0.0, (double) ls.volume, ls.ownSound ? 1.0 : 0.0, (double) ls.cutoff, (double) ls.resonance,
                              ls.env.custom ? 1.0 : 0.0, (double) ls.env.attack, (double) ls.env.decay, (double) ls.env.sustain, (double) ls.env.release,
                              ls.ownPan ? 1.0 : 0.0, (double) ls.pan,
                              ls.ownArp ? 1.0 : 0.0, ls.arp.on ? 1.0 : 0.0, (double) ls.arp.pattern, (double) ls.arp.rate, (double) ls.arp.octaves, (double) ls.arp.gate,
                              ls.ownFx ? 1.0 : 0.0 })
                out.push_back(v);
            pushEffects(ls.effects, out);
        }

        void pushLine(const std::vector<AutoPoint>& line, std::vector<double>& out)
        {
            out.push_back((double) line.size());
            for (const auto& p : line) { out.push_back(p.beat); out.push_back((double) p.value); }
        }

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

        void readEffects(Reader& r, std::vector<EffectSlot>& effects, bool capped)
        {
            const int ne = r.count(5);
            for (int k = 0; k < ne && r.ok; ++k)
            {
                EffectSlot e;
                e.type = (EffectType) r.index(0, (int) EffectType::vst);
                e.bypass = r.next() != 0.0;
                for (float& p : e.p) p = (float) r.next();
                if (!capped || (int) effects.size() < maxEffects)
                    effects.push_back(e);
            }
        }

        void readLane(Reader& r, LaneSettings& ls)
        {
            ls.muted = r.next() != 0.0;
            ls.volume = std::clamp((float) r.next(), 0.0f, maxVolume);
            ls.ownSound = r.next() != 0.0;
            ls.cutoff = (float) r.next(); ls.resonance = (float) r.next();
            ls.env.custom = r.next() != 0.0;
            ls.env.attack = (float) r.next(); ls.env.decay = (float) r.next(); ls.env.sustain = (float) r.next(); ls.env.release = (float) r.next();
            ls.ownPan = r.next() != 0.0;
            ls.pan = (float) r.next();
            ls.ownArp = r.next() != 0.0;
            ls.arp.on = r.next() != 0.0;
            ls.arp.pattern = r.index(0, arpNumPatterns - 1);
            ls.arp.rate = r.index(0, arpNumRates - 1);
            ls.arp.octaves = r.index(1, 3);
            ls.arp.gate = (float) r.next();
            ls.ownFx = r.next() != 0.0;
            readEffects(r, ls.effects, true);
        }

        void readLine(Reader& r, std::vector<AutoPoint>& line)
        {
            const int n = r.count(2);
            for (int k = 0; k < n && r.ok; ++k)
            {
                AutoPoint p;
                p.beat = r.next(); p.value = (float) r.next();
                line.push_back(p);
            }
        }
    }

    void write(const Song& song, std::vector<double>& out)
    {
        out.clear();
        out.push_back(version);
        out.push_back(song.bpm);
        out.push_back((double) song.masterVolume);
        out.push_back((double) song.timeSigNum);
        out.push_back((double) song.timeSigDen);
        out.push_back((double) std::min((int) song.tracks.size(), maxTracks));
        int written = 0;
        for (const auto& t : song.tracks)
        {
            if (written++ >= maxTracks)
                break;
            for (double v : { (double) (int) t.instrument, (double) t.cutoff, (double) t.resonance, (double) t.volume, (double) t.pan, t.mute ? 1.0 : 0.0,
                              t.env.custom ? 1.0 : 0.0, (double) t.env.attack, (double) t.env.decay, (double) t.env.sustain, (double) t.env.release,
                              t.arp.on ? 1.0 : 0.0, (double) t.arp.pattern, (double) t.arp.rate, (double) t.arp.octaves, (double) t.arp.gate,
                              (double) t.patch.detune, (double) t.patch.spread, (double) t.patch.glide,
                              (double) t.patch.lfoDelay, (double) t.patch.lfoFreq, (double) t.patch.lfoAmt,
                              (double) t.patch.osc2Level, (double) t.patch.osc2Pitch, (double) t.patch.osc2Detune,
                              (double) t.patch.extraFor, (double) t.patch.extra[0], (double) t.patch.extra[1], (double) t.patch.extra[2], (double) t.patch.extra[3], (double) t.patch.extra[4] })
                out.push_back(v);

            out.push_back(t.eq.on ? 1.0 : 0.0);
            for (float v : t.eq.freq) out.push_back((double) v);
            for (float v : t.eq.gain) out.push_back((double) v);

            pushEffects(t.effects, out);
            pushLine(t.volumeAuto, out);

            const int nl = std::min((int) t.laneSet.size(), laneSlots);
            out.push_back((double) nl);
            for (int l = 0; l < nl; ++l)
                pushLane(t.laneSet[(size_t) l], out);
            const int na = std::min((int) t.laneAuto.size(), laneSlots);
            out.push_back((double) na);
            for (int l = 0; l < na; ++l)
                pushLine(t.laneAuto[(size_t) l], out);

            out.push_back((double) t.clips.size());
            for (const auto& c : t.clips)
            {
                out.push_back(c.start); out.push_back(c.length); out.push_back(c.patternLength);
                out.push_back((double) c.lane); out.push_back(c.muted ? 1.0 : 0.0); out.push_back(c.arp ? 1.0 : 0.0);
                LaneSettings over = c.over;
                over.muted = false;
                pushLane(over, out);
                out.push_back((double) c.notes.size());
                for (const auto& n : c.notes)
                {
                    out.push_back(n.start); out.push_back(n.length); out.push_back((double) n.pitch); out.push_back((double) n.velocity);
                    out.push_back((double) (n.tone * 2 + (n.muted ? 1 : 0)));
                }
            }
        }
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
        s.timeSigNum = r.index(1, 16);
        s.timeSigDen = r.index(1, 16);
        const int numTracks = r.count(45);   // an empty track still takes 45 values
        if (!r.ok || numTracks > maxTracks)
            return false;

        s.tracks.clear();
        for (int ti = 0; ti < numTracks && r.ok; ++ti)
        {
            Track t;
            t.instrument = (Instrument) r.index(0, (int) lastInstrument);
            t.cutoff = (float) r.next(); t.resonance = (float) r.next(); t.volume = (float) r.next(); t.pan = (float) r.next();
            t.mute = r.next() != 0.0;
            t.env.custom = r.next() != 0.0;
            t.env.attack = (float) r.next(); t.env.decay = (float) r.next(); t.env.sustain = (float) r.next(); t.env.release = (float) r.next();
            t.arp.on = r.next() != 0.0;
            t.arp.pattern = r.index(0, arpNumPatterns - 1);
            t.arp.rate = r.index(0, arpNumRates - 1);
            t.arp.octaves = r.index(1, 3);
            t.arp.gate = (float) r.next();
            auto& sp = t.patch;
            for (float* v : { &sp.detune, &sp.spread, &sp.glide, &sp.lfoDelay, &sp.lfoFreq, &sp.lfoAmt, &sp.osc2Level, &sp.osc2Pitch, &sp.osc2Detune })
                *v = (float) r.next();
            sp.extraFor = r.index(-1, (int) lastInstrument);
            for (auto& v : sp.extra)
                v = (float) r.next();

            t.eq.on = r.next() != 0.0;
            for (float& v : t.eq.freq) v = std::clamp((float) r.next(), Eq::lowest, Eq::highest);
            for (float& v : t.eq.gain) v = std::clamp((float) r.next(), -Eq::maxGain, Eq::maxGain);

            readEffects(r, t.effects, false);
            readLine(r, t.volumeAuto);

            const int nl = r.count(laneBlockMin);
            if (nl > laneSlots) r.ok = false;
            for (int k = 0; k < nl && r.ok; ++k)
            {
                t.laneSet.emplace_back();
                readLane(r, t.laneSet.back());
            }
            const int na = r.count(1);
            if (na > laneSlots) r.ok = false;
            for (int k = 0; k < na && r.ok; ++k)
            {
                t.laneAuto.emplace_back();
                readLine(r, t.laneAuto.back());
            }

            const int nc = r.count(laneBlockMin + 7);
            for (int k = 0; k < nc && r.ok; ++k)
            {
                Clip c;
                c.start = r.next(); c.length = r.next(); c.patternLength = r.next();
                c.lane = r.index(0, 64);
                c.muted = r.next() != 0.0;
                c.arp = r.next() != 0.0;
                readLane(r, c.over);
                c.over.muted = false;
                const int nn = r.count(5);
                c.notes.reserve((size_t) nn);
                for (int m = 0; m < nn && r.ok; ++m)
                {
                    Note n;
                    n.start = r.next(); n.length = r.next(); n.pitch = r.index(0, 127); n.velocity = (float) r.next();
                    const auto flags = (std::uint64_t) std::clamp(r.next(), 0.0, 1.0e15);
                    n.muted = (flags & 1) != 0;
                    n.tone = flags >> 1;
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
