#pragma once

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>
#include "../engine/Song.h"

// Several highlighted clips edited together in the Notes / Steps view: their notes are put into one temporary clip
// (`merged`) that spans all of them; edits happen there, and commit() distributes the notes back to the real clips.
struct ClipGroup
{
    std::vector<std::pair<int, int>> refs;   // (track, clip index) of the members
    Clip merged;
    bool active = false;
    double fitLength = 0.0;   // length of the main clip: the zoom fits this, not the whole span
    std::vector<std::pair<double, double>> spans;   // where the member clips are inside the merged clip (start, end), by start
    double mainOffset = 0.0;  // where the main clip starts inside the merged clip

    // Returns false when fewer than two valid clips are given (the group stays off then).
    bool build(const Song& song, std::vector<std::pair<int, int>> members, int mainTrack = -1, int mainClip = -1)
    {
        active = false;
        refs.clear();
        for (const auto& r : members)
            if (r.first >= 0 && r.first < (int) song.tracks.size() && r.second >= 0 && r.second < (int) song.tracks[(size_t) r.first].clips.size())
                refs.push_back(r);
        if (refs.size() < 2)
            return false;
        double lo = 1.0e18, hi = 0.0;
        for (const auto& r : refs)
        {
            const auto& c = song.tracks[(size_t) r.first].clips[(size_t) r.second];
            lo = std::min(lo, c.start);
            hi = std::max(hi, c.start + c.length);
        }
        merged = Clip();
        fitLength = hi - lo;
        mainOffset = 0.0;
        for (const auto& r : refs)
            if (r.first == mainTrack && r.second == mainClip)
            {
                const auto& mc = song.tracks[(size_t) r.first].clips[(size_t) r.second];
                fitLength = mc.length;
                mainOffset = mc.start - lo;
            }
        spans.clear();
        for (const auto& r : refs)
        {
            const auto& sc = song.tracks[(size_t) r.first].clips[(size_t) r.second];
            spans.emplace_back(sc.start - lo, sc.start + sc.length - lo);
        }
        std::sort(spans.begin(), spans.end());
        merged.start = lo;
        merged.length = hi - lo;
        hidden.assign(refs.size(), {});
        for (int k = 0; k < (int) refs.size(); ++k)
        {
            const auto& c = song.tracks[(size_t) refs[(size_t) k].first].clips[(size_t) refs[(size_t) k].second];
            for (auto n : c.notes)
            {
                if (n.start < -1.0e-9 || n.start >= c.length - 1.0e-9)
                {
                    n.src = -1;
                    hidden[(size_t) k].push_back(n);   // cut off by the clip's end: kept, but not shown
                    continue;
                }
                n.src = k;
                n.start += c.start - lo;
                merged.notes.push_back(n);
            }
        }
        active = true;
        return true;
    }

    // True when a position lies in a gap between the member clips (there, nothing can be added or dropped).
    bool inGap(double rel) const
    {
        if (!active)
            return false;
        for (const auto& s : spans)
            if (rel >= s.first - 1.0e-9 && rel < s.second - 1.0e-9)
                return false;
        return true;
    }

    // The gaps between the member clips (start, end), for drawing.
    std::vector<std::pair<double, double>> gaps() const
    {
        std::vector<std::pair<double, double>> g;
        double reach = 0.0;
        for (const auto& s : spans)
        {
            if (s.first > reach + 1.0e-9)
                g.emplace_back(reach, s.first);
            reach = std::max(reach, s.second);
        }
        return g;
    }

    // Writes the merged notes back into the clips (notes now lying in another member clip move over to it).
    void commit(Song& song)
    {
        if (!active)
            return;
        std::vector<std::vector<Note>> out(refs.size());
        auto clipOf = [&](int k) -> Clip& { return song.tracks[(size_t) refs[(size_t) k].first].clips[(size_t) refs[(size_t) k].second]; };
        for (auto n : merged.notes)
        {
            const double abs = merged.start + n.start;
            int target = -1;
            if (n.src >= 0 && n.src < (int) refs.size())
            {
                const auto& c = clipOf(n.src);
                if (abs >= c.start - 1.0e-9 && abs < c.start + c.length - 1.0e-9)
                    target = n.src;
            }
            for (int k = 0; k < (int) refs.size() && target < 0; ++k)
            {
                const auto& c = clipOf(k);
                if (abs >= c.start - 1.0e-9 && abs < c.start + c.length - 1.0e-9)
                    target = k;
            }
            if (target < 0)   // in a gap or outside: stays with its own clip, else the nearest one
            {
                if (n.src >= 0 && n.src < (int) refs.size())
                    target = n.src;
                else
                {
                    double best = 1.0e18;
                    for (int k = 0; k < (int) refs.size(); ++k)
                    {
                        const auto& c = clipOf(k);
                        const double d = abs < c.start ? c.start - abs : abs - (c.start + c.length);
                        if (d < best) { best = d; target = k; }
                    }
                }
            }
            n.start = abs - clipOf(target).start;
            n.src = -1;
            out[(size_t) target].push_back(n);
        }
        for (int k = 0; k < (int) refs.size(); ++k)
        {
            auto& c = clipOf(k);
            c.notes = std::move(out[(size_t) k]);
            for (const auto& h : hidden[(size_t) k])
                c.notes.push_back(h);
        }
    }

private:
    std::vector<std::vector<Note>> hidden;
};
