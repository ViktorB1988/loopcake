#pragma once

#include "ArpLog.h"
#include "MidiEvent.h"
#include "Rng.h"
#include "Song.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace engine
{
    // Per-track arpeggiator: turns the notes that arrive for a track into a stepped pattern.
    class Arpeggiator
    {
    public:
        bool wasOn = false;   // was switched on in a previous block (so it still has to let go of its note when switched off)

        // `in` holds the events of this block (sorted by position); `out` receives the result (sorted, stable).
        // clock = position of the block start in samples, stepLen = samples per arp step.
        void process(const std::vector<MidiEvent>& in, std::vector<MidiEvent>& out, int n, const Arp& cfg, double clock, double stepLen, bool reset,
                     ArpLog* log = nullptr, std::int64_t frame = 0)   // log: reports the notes played; frame: stream time of the block start
        {
            out.clear();

            auto stopNote = [&](int at)
            {
                for (int p : sounding)
                    out.push_back(MidiEvent::noteOff(1, p, at));
                sounding.clear();
                gateOffAt = -1.0;
                closeLogged(log, frame + at);
            };

            if (reset)
            {
                held.clear();
                sounding.clear();
                closeLogged(log, frame);
                stepIndex = 0;
                gateOffAt = -1.0;
            }

            if (!cfg.on)   // switched off: let go of the last note and pass the notes through again
            {
                stopNote(0);
                held.clear();
                wasOn = false;
                out.insert(out.end(), in.begin(), in.end());
                sortStable(out);
                return;
            }
            wasOn = true;

            size_t next = 0;
            auto applyUpTo = [&](int pos)
            {
                while (next < in.size() && in[next].pos <= pos)
                {
                    const auto& m = in[next];
                    if (m.isNoteOn())
                    {
                        if (held.empty())
                            stepIndex = 0;   // a new chord starts the pattern from the beginning
                        held.emplace_back(m.note(), m.velocity());
                    }
                    else if (m.isNoteOff())
                    {
                        for (size_t i = 0; i < held.size(); ++i)
                            if (held[i].first == m.note()) { held.erase(held.begin() + (long) i); break; }
                        if (held.empty())
                            stopNote(m.pos);
                    }
                    else if (m.isAllNotesOff() || m.isAllSoundOff())
                    {
                        held.clear();
                        stopNote(m.pos);
                    }
                    else
                        out.push_back(m);   // pitch wheel, controllers ... pass through
                    ++next;
                }
            };

            auto gateEndsBefore = [&](int limit)   // the gate closes inside this block
            {
                if (!sounding.empty() && gateOffAt >= 0.0 && gateOffAt < clock + limit)
                    stopNote(std::max(0, (int) (gateOffAt - clock)));
            };

            double k = std::ceil(clock / stepLen - 1.0e-9);
            while (k * stepLen < clock + n)
            {
                const int sp = std::clamp((int) (k * stepLen - clock), 0, n - 1);
                gateEndsBefore(sp);
                applyUpTo(sp);
                stopNote(sp);
                if (!held.empty())
                {
                    std::vector<int> pitches;
                    for (auto& h : held) pitches.push_back(h.first);
                    if (cfg.pattern != 4)
                        std::sort(pitches.begin(), pitches.end());
                    std::vector<int> seq;
                    for (int o = 0; o < cfg.octaves; ++o)
                        for (int p : pitches)
                            if (p + 12 * o <= 127) seq.push_back(p + 12 * o);
                    const int size = (int) seq.size();
                    if (cfg.pattern == 9)   // chord: every note at once
                    {
                        for (int p : seq)
                        {
                            out.push_back(MidiEvent::noteOn(1, p, held.front().second, sp));
                            sounding.push_back(p);
                        }
                        if (log != nullptr)
                            for (int p : pitches) logged.push_back(log->start(p, frame + sp));
                    }
                    else
                    {
                        const int pick = arpPick(cfg.pattern, stepIndex, size, rng);
                        const int note = seq[(size_t) pick];
                        out.push_back(MidiEvent::noteOn(1, note, held.front().second, sp));
                        sounding.push_back(note);
                        if (log != nullptr)   // (seq runs octave by octave over the held notes, so this is the note it came from)
                            logged.push_back(log->start(pitches[(size_t) pick % pitches.size()], frame + sp));
                    }
                    ++stepIndex;
                    gateOffAt = k * stepLen + stepLen * cfg.gate;
                }
                k += 1.0;
            }
            gateEndsBefore(n);
            applyUpTo(n);
            sortStable(out);
        }

    private:
        void closeLogged(ArpLog* log, std::int64_t at)
        {
            if (log != nullptr)
                for (int i : logged) log->stop(i, at);
            logged.clear();
        }

        // A MidiBuffer keeps its events in time order (new events go after existing ones at the same time).
        static void sortStable(std::vector<MidiEvent>& v)
        {
            std::stable_sort(v.begin(), v.end(), [](const MidiEvent& a, const MidiEvent& b) { return a.pos < b.pos; });
        }

        std::vector<std::pair<int, int>> held;   // notes held down (pitch, velocity), in the order they came
        int stepIndex = 0;
        std::vector<int> sounding;               // notes currently held on by the arp (several in chord mode)
        std::vector<int> logged;                 // their entries in the ArpLog
        double gateOffAt = -1.0;                 // absolute sample position where the sounding note ends
        Rng rng;
    };
}
