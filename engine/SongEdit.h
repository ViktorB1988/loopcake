#pragma once

#include "Song.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

// Pure song edits: they change a Song and nothing else (no UI, no audio engine, no undo).
// The app calls them, then publishes the result. A clip is addressed by (track, clip index).
// Every function validates its indices and returns false / an empty Result when nothing was done.
namespace SongEdit
{
    struct Result
    {
        bool ok = false;
        int track = -1, clip = -1;   // clip the edit leaves highlighted (-1 = none)
        explicit operator bool() const { return ok; }
    };

    inline bool validTrack(const Song& s, int t) { return t >= 0 && t < (int) s.tracks.size(); }
    inline bool validClip(const Song& s, int t, int i) { return validTrack(s, t) && i >= 0 && i < (int) s.tracks[(size_t) t].clips.size(); }

    // Moves a clip (also to another track) to the nearest free spot at or after `newStart`.
    // `lane` >= 0 puts it on that take lane (where it only has to avoid the clips of that lane); -1 keeps its lane (lane 0 on another track).
    inline Result moveClip(Song& s, int from, int clip, int to, double newStart, int lane = -1)
    {
        if (!validClip(s, from, clip) || !validTrack(s, to))
            return {};
        auto& source = s.tracks[(size_t) from].clips;
        Clip moved = std::move(source[(size_t) clip]);
        source.erase(source.begin() + clip);
        auto& target = s.tracks[(size_t) to].clips;
        if (lane >= 0) moved.lane = lane;
        else if (from != to) moved.lane = 0;   // lanes are per track; tidyTakes finds the right one
        moved.start = freeClipStart(target, std::max(0.0, newStart), moved.length, -1, false, moved.lane);
        target.push_back(std::move(moved));
        return { true, to, (int) target.size() - 1 };
    }

    // Where a dragged clip of `length` beats lands when its start or end is within `reach` beats of the start or end of
    // another clip (any track or lane), so clips can be lined up even off the grid. Returns `at` if none is that close.
    // `skip` = (track, clip index) of the clips that move along.
    inline double edgeSnap(const Song& s, const std::vector<std::pair<int, int>>& skip, double at, double length, double reach)
    {
        double best = at, bestDist = reach;
        for (int t = 0; t < (int) s.tracks.size(); ++t)
            for (int i = 0; i < (int) s.tracks[(size_t) t].clips.size(); ++i)
            {
                if (std::find(skip.begin(), skip.end(), std::make_pair(t, i)) != skip.end())
                    continue;
                const auto& c = s.tracks[(size_t) t].clips[(size_t) i];
                for (double edge : { c.start, c.start + c.length })
                    for (double start : { edge, edge - length })
                        if (start >= 0.0 && std::abs(start - at) <= bestDist)
                        {
                            best = start;
                            bestDist = std::abs(start - at);
                        }
            }
        return best;
    }

    // Moves several clips together: `delta` beats sideways, `dTrack` tracks down, `dLane` take lanes down (lanes count within the
    // target track). Nothing moves if one clip would leave the tracks or go above the first lane. Returns where the clips are
    // now (track, clip index), in the order given; empty if nothing moved. (tidyTakes later resolves overlaps by pushing clips to free lanes.)
    inline std::vector<std::pair<int, int>> moveClipsTo(Song& s, const std::vector<std::pair<int, int>>& sel, double delta, int dTrack, int dLane)
    {
        std::vector<std::pair<int, int>> placed;
        if (sel.empty())
            return placed;
        double minStart = 1.0e18;
        for (const auto& p : sel)
        {
            if (!validClip(s, p.first, p.second) || !validTrack(s, p.first + dTrack))
                return placed;
            const auto& c = s.tracks[(size_t) p.first].clips[(size_t) p.second];
            if (c.lane + dLane < 0)
                return placed;
            minStart = std::min(minStart, c.start);
        }
        delta = std::max(delta, -minStart);
        if (dTrack == 0)
        {
            for (const auto& p : sel)
            {
                auto& c = s.tracks[(size_t) p.first].clips[(size_t) p.second];
                c.start += delta;
                c.lane += dLane;
                placed.push_back(p);
            }
            return placed;
        }
        // Another track: take the clips out (highest index first so the numbers stay valid), then add them to their new tracks.
        std::vector<std::pair<int, int>> order = sel;
        std::sort(order.begin(), order.end(), [](auto& a, auto& b) { return a.first != b.first ? a.first < b.first : a.second > b.second; });
        std::vector<std::pair<std::pair<int, int>, Clip>> taken;
        for (const auto& p : order)
        {
            auto& src = s.tracks[(size_t) p.first].clips;
            taken.emplace_back(p, std::move(src[(size_t) p.second]));
            src.erase(src.begin() + p.second);
        }
        placed.assign(sel.size(), { -1, -1 });
        for (auto& [from, clip] : taken)
        {
            clip.start += delta;
            clip.lane += dLane;
            auto& dst = s.tracks[(size_t) (from.first + dTrack)].clips;
            dst.push_back(std::move(clip));
            for (size_t k = 0; k < sel.size(); ++k)
                if (sel[k] == from) placed[k] = { from.first + dTrack, (int) dst.size() - 1 };
        }
        return placed;
    }

    // Sideways drag of several clips: how far they can go before one of them touches a clip that stays behind (same
    // track and lane). The whole group stops there, so none of them ends up on another lane.
    inline double stopAtClips(const Song& s, const std::vector<std::pair<int, int>>& sel, double delta)
    {
        for (const auto& p : sel)
        {
            if (!validClip(s, p.first, p.second))
                continue;
            const auto& clips = s.tracks[(size_t) p.first].clips;
            const Clip& c = clips[(size_t) p.second];
            for (int i = 0; i < (int) clips.size(); ++i)
            {
                const Clip& o = clips[(size_t) i];
                if (o.lane != c.lane || std::find(sel.begin(), sel.end(), std::make_pair(p.first, i)) != sel.end())
                    continue;
                if (delta < 0.0 && o.start + o.length <= c.start + 1.0e-9)
                    delta = std::max(delta, std::min(0.0, o.start + o.length - c.start));
                else if (delta > 0.0 && o.start >= c.start + c.length - 1.0e-9)
                    delta = std::min(delta, std::max(0.0, o.start - (c.start + c.length)));
            }
        }
        return delta;
    }

    // Moves several clips sideways by the same distance (never before the song start). Indices stay valid.
    inline bool moveClipsBy(Song& s, const std::vector<std::pair<int, int>>& sel, double delta)
    {
        bool any = false;
        for (const auto& p : sel)
            if (validClip(s, p.first, p.second))
            {
                auto& c = s.tracks[(size_t) p.first].clips[(size_t) p.second];
                c.start = std::max(0.0, c.start + delta);
                any = true;
            }
        return any;
    }

    // Changes a clip's extent. Notes keep their place on the timeline; those outside stay in the clip (silent)
    // and come back when the clip grows again. Never runs into a neighbouring clip on the same lane.
    inline bool trimClip(Song& s, int t, int i, double newStart, double newEnd)
    {
        if (!validClip(s, t, i) || newEnd - newStart < 1.0)
            return false;
        auto& clips = s.tracks[(size_t) t].clips;
        clampClipExtent(clips, i, newStart, newEnd);
        if (newEnd - newStart < 1.0)
            return false;
        auto& clip = clips[(size_t) i];
        const double delta = newStart - clip.start;
        if (clip.patternLength <= 0.0)   // a looped clip only changes its extent: the pattern repeats to fill it
            for (auto& n : clip.notes)
                n.start -= delta;
        clip.start = newStart;
        clip.length = newEnd - newStart;
        return true;
    }

    // Loop on: the pattern is the clip's current length. Loop off: the repeats become real notes.
    inline bool toggleLoop(Song& s, int t, int i)
    {
        if (!validClip(s, t, i))
            return false;
        auto& clip = s.tracks[(size_t) t].clips[(size_t) i];
        if (clip.patternLength > 0.0)
            bakeLoop(clip);
        else
            clip.patternLength = clip.length;
        return true;
    }

    // Copy of a clip right after the original (or at the next free spot).
    inline Result duplicateClip(Song& s, int t, int i)
    {
        if (!validClip(s, t, i))
            return {};
        auto& clips = s.tracks[(size_t) t].clips;
        Clip copy = clips[(size_t) i];
        clearLooped(copy);
        copy.start = freeClipStart(clips, copy.start + copy.length, copy.length, -1, true, copy.lane);
        clips.push_back(std::move(copy));
        return { true, t, (int) clips.size() - 1 };
    }

    // Puts a copy of `clip` on a track at `beat` (rounded to a quarter), directly after an existing clip, never on top of one.
    inline Result pasteClip(Song& s, const Clip& clip, int track, double beat, int lane = 0)
    {
        if (!validTrack(s, track))
            return {};
        Clip copy = clip;
        clearLooped(copy);
        copy.start = std::max(0.0, std::round(beat * 4.0) / 4.0);
        auto& clips = s.tracks[(size_t) track].clips;
        copy.lane = std::max(0, lane);
        copy.start = freeClipStart(clips, copy.start, copy.length, -1, true, copy.lane);
        clips.push_back(std::move(copy));
        return { true, track, (int) clips.size() - 1 };
    }

    // A clip that is remembered while the song is edited (clips have no id): where it is and what it holds.
    struct ClipMark
    {
        int track = -1, clip = -1;
        Clip was;
    };
    // The clips Loop repeats when it is set on a whole track (lane -1) or on one take lane of it.
    inline std::vector<std::pair<int, int>> clipsOfLane(const Song& s, int track, int lane)
    {
        std::vector<std::pair<int, int>> found;
        if (track >= 0 && track < (int) s.tracks.size())
            for (int i = 0; i < (int) s.tracks[(size_t) track].clips.size(); ++i)
                if (lane < 0 || s.tracks[(size_t) track].clips[(size_t) i].lane == lane)
                    found.emplace_back(track, i);
        return found;
    }

    // Finds the marked clip again after edits, moves and deletions of other clips. False: it is gone.
    inline bool followClip(const Song& s, ClipMark& m)
    {
        const auto sameContent = [&m](const Clip& c)
        {
            if (std::abs(c.length - m.was.length) > 1.0e-9 || c.notes.size() != m.was.notes.size())
                return false;
            for (size_t i = 0; i < c.notes.size(); ++i)
                if (c.notes[i].pitch != m.was.notes[i].pitch || std::abs(c.notes[i].start - m.was.notes[i].start) > 1.0e-9)
                    return false;
            return true;
        };
        const auto samePlace = [&m](const Clip& c) { return c.lane == m.was.lane && std::abs(c.start - m.was.start) < 1.0e-9; };
        const auto found = [&](int t, int i) { m = { t, i, s.tracks[(size_t) t].clips[(size_t) i] }; return true; };
        const auto search = [&](int t, auto&& fits)
        {
            if (validTrack(s, t))
                for (int i = 0; i < (int) s.tracks[(size_t) t].clips.size(); ++i)
                    if (fits(s.tracks[(size_t) t].clips[(size_t) i]))
                        return i;
            return -1;
        };
        const bool there = validClip(s, m.track, m.clip);
        const Clip* now = there ? &s.tracks[(size_t) m.track].clips[(size_t) m.clip] : nullptr;
        if (there && samePlace(*now) && sameContent(*now))
            return found(m.track, m.clip);
        if (const int i = search(m.track, [&](const Clip& c) { return samePlace(c) && sameContent(c); }); i >= 0)
            return found(m.track, i);   // (another clip number)
        if (there && (samePlace(*now) || sameContent(*now)))
            return found(m.track, m.clip);   // (edited, or moved)
        if (const int i = search(m.track, samePlace); i >= 0)
            return found(m.track, i);
        for (int t = 0; t < (int) s.tracks.size(); ++t)   // moved to another place or track
            if (const int i = search(t, sameContent); i >= 0)
                return found(t, i);
        return false;
    }

    // Would pasting `source` into `target` add nothing (the clip itself, or a copy of it)?
    inline bool sameNotes(const Clip& source, const Clip& target)
    {
        auto list = [](const Clip& c)
        {
            std::vector<std::pair<double, int>> v;
            forEachClipNote(c, [&](double at, double, const Note& n) { v.emplace_back(at - c.start, n.pitch); });
            std::sort(v.begin(), v.end());
            return v;
        };
        return list(source) == list(target);
    }

    // The notes of `source` join the clip, at the same places counted from the clip's start. A shorter clip grows when
    // the room behind it is free (else the notes past its end stay silent). A note that is already there is not doubled.
    // Returns false when some notes ended up past the end.
    inline bool pasteNotesInto(Song& s, const Clip& source, int track, int clip)
    {
        if (!validClip(s, track, clip))
            return true;
        auto& clips = s.tracks[(size_t) track].clips;
        auto& target = clips[(size_t) clip];
        bakeLoop(target);
        if (source.length > target.length + 1.0e-9
            && freeClipStart(clips, target.start, source.length, clip, true, target.lane) <= target.start + 1.0e-9)
            target.length = source.length;
        bool all = true;
        forEachClipNote(source, [&](double at, double length, const Note& n)
        {
            Note copy = n;
            copy.start = at - source.start;
            copy.length = length;
            copy.looped = false;
            for (const auto& old : target.notes)
                if (old.pitch == copy.pitch && std::abs(old.start - copy.start) < 1.0e-6)
                    return;
            all = all && copy.start < target.length - 1.0e-9;
            target.notes.push_back(copy);
        });
        return all;
    }

    // Puts copies of several clips (each with the track it came from) back with the same distances between them and on their own
    // lanes, starting at `beat`; when that would run into clips on the same lane, the whole group moves on to just behind them.
    // Returns where the copies are (track, clip index), in the order given.
    inline std::vector<std::pair<int, int>> pasteClips(Song& s, const std::vector<std::pair<int, Clip>>& group, double beat)
    {
        std::vector<std::pair<int, int>> placed;
        double lo = 1.0e18;
        for (const auto& g : group)
            if (validTrack(s, g.first))
                lo = std::min(lo, g.second.start);
        if (lo > 1.0e17)
            return placed;
        double shift = std::max(0.0, std::round(beat * 4.0) / 4.0);
        for (int pass = 0; pass < 400; ++pass)
        {
            bool moved = false;
            for (const auto& g : group)
            {
                if (!validTrack(s, g.first))
                    continue;
                const double st = g.second.start - lo + shift;
                for (const auto& c : s.tracks[(size_t) g.first].clips)
                    if (c.lane == g.second.lane && st < c.start + c.length - 1.0e-9 && st + g.second.length > c.start + 1.0e-9)
                    {
                        shift = c.start + c.length - (g.second.start - lo);
                        moved = true;
                        break;
                    }
                if (moved)
                    break;
            }
            if (!moved)
                break;
        }
        for (const auto& g : group)
        {
            if (!validTrack(s, g.first))
                continue;
            Clip copy = g.second;
            clearLooped(copy);
            copy.start = g.second.start - lo + shift;
            auto& clips = s.tracks[(size_t) g.first].clips;
            clips.push_back(std::move(copy));
            placed.emplace_back(g.first, (int) clips.size() - 1);
        }
        return placed;
    }

    // The clip of a track under `beat` (the one on the lowest lane if several overlap), or -1.
    inline int clipAt(const Song& s, int t, double beat)
    {
        if (!validTrack(s, t))
            return -1;
        const auto& clips = s.tracks[(size_t) t].clips;
        int best = -1;
        for (int k = 0; k < (int) clips.size(); ++k)
        {
            const auto& c = clips[(size_t) k];
            if (beat > c.start && beat < c.start + c.length && (best < 0 || c.lane < clips[(size_t) best].lane))
                best = k;
        }
        return best;
    }

    // Splits a clip at `beat` (rounded to a quarter beat). A looped clip is baked first. Notes crossing the cut are cut in two.
    // The left half keeps the clip's index, the right half is appended; both stay on the clip's lane.
    inline Result splitClip(Song& s, int t, int i, double beat)
    {
        if (!validClip(s, t, i))
            return {};
        auto& clips = s.tracks[(size_t) t].clips;
        bakeLoop(clips[(size_t) i]);
        const Clip original = clips[(size_t) i];
        const double cut = std::round((beat - original.start) * 4.0) / 4.0;
        if (cut <= 0.0 || cut >= original.length)
            return {};   // not inside the clip

        Clip left = original, right = original;   // both halves keep the clip's settings (muted, ARP, own sound, lane); the title stays on the left
        left.notes.clear();
        right.notes.clear();
        right.name.clear();
        left.start = original.start;
        left.length = cut;
        right.start = original.start + cut;
        right.length = original.length - cut;
        for (auto n : original.notes)
        {
            const double end = n.start + n.length;
            if (end <= cut)
                left.notes.push_back(n);
            else if (n.start >= cut)
            {
                n.start -= cut;
                right.notes.push_back(n);
            }
            else   // crosses the cut
            {
                Note a = n, b = n;
                a.length = cut - n.start;
                b.start = 0.0;
                b.length = end - cut;
                left.notes.push_back(a);
                right.notes.push_back(b);
            }
        }
        clips[(size_t) i] = std::move(left);
        clips.push_back(std::move(right));
        return { true, t, i };
    }

    // Scales a clip in time by `factor` (> 1 slower, < 1 faster): note starts and lengths are scaled and the clip gets that much longer
    // or shorter, rounded up to whole bars (at least one). Refuses (false) when the next clip on the lane is in the way.
    inline bool stretchClip(Song& s, int t, int i, double factor)
    {
        if (!validClip(s, t, i) || !(factor > 0.0))
            return false;
        auto& clips = s.tracks[(size_t) t].clips;
        auto& c = clips[(size_t) i];
        const double bar = s.barBeats();
        const double wanted = std::max(bar, std::ceil(c.length * factor / bar - 1.0e-9) * bar);
        double a = c.start, b = c.start + wanted;
        clampClipExtent(clips, i, a, b);
        if (b - a < wanted - 1.0e-9)
            return false;
        for (auto& n : c.notes)
        {
            n.start *= factor;
            n.length = std::max(1.0 / 64.0, n.length * factor);
        }
        c.length = wanted;
        return true;
    }

    // After an edit: a clip only grows when a note now ends past it, and then in whole bars, never into the next clip on the lane.
    // A looped clip keeps its length. (A clip ending inside a bar, e.g. a cut take, is not rounded up just because a note was muted:
    // it would run into its neighbour, which would then move to another lane.)
    inline void growClip(std::vector<Clip>& clips, int index, double noteEnd, double bar)
    {
        auto& c = clips[(size_t) index];
        if (c.patternLength > 0.0 || noteEnd <= c.length + 1.0e-6)
            return;
        double a = c.start, b = c.start + std::ceil(noteEnd / bar - 1.0e-9) * bar;
        clampClipExtent(clips, index, a, b);
        c.length = std::max(c.length, b - c.start);
    }

    // True when the clips can be combined: at least two, all on the same track.
    inline bool canCombine(const Song& s, const std::vector<std::pair<int, int>>& sel)
    {
        if (sel.size() < 2)
            return false;
        for (const auto& p : sel)
            if (!validClip(s, p.first, p.second) || p.first != sel.front().first)
                return false;
        return true;
    }

    // Joins several clips of one track into one clip that spans them all; notes keep their place on the timeline.
    // The earliest clip stays (name, lane); looped clips are baked first. Returns the combined clip.
    inline Result combineClips(Song& s, std::vector<std::pair<int, int>> sel)
    {
        if (!canCombine(s, sel))
            return {};
        const int t = sel.front().first;
        auto& clips = s.tracks[(size_t) t].clips;
        std::sort(sel.begin(), sel.end(), [&](const auto& a, const auto& b) { return clips[(size_t) a.second].start < clips[(size_t) b.second].start; });
        const int keep = sel.front().second;
        double lo = 1.0e18, hi = 0.0;
        for (const auto& p : sel)
        {
            bakeLoop(clips[(size_t) p.second]);
            lo = std::min(lo, clips[(size_t) p.second].start);
            hi = std::max(hi, clips[(size_t) p.second].start + clips[(size_t) p.second].length);
        }
        Clip joined = clips[(size_t) keep];
        joined.notes.clear();
        joined.start = lo;
        joined.length = hi - lo;
        for (const auto& p : sel)
            for (auto n : clips[(size_t) p.second].notes)
            {
                n.start += clips[(size_t) p.second].start - lo;
                joined.notes.push_back(n);
            }
        std::stable_sort(joined.notes.begin(), joined.notes.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
        clips[(size_t) keep] = std::move(joined);
        std::vector<int> gone;
        for (size_t k = 1; k < sel.size(); ++k)
            gone.push_back(sel[k].second);
        std::sort(gone.begin(), gone.end(), std::greater<int>());
        int newIndex = keep;
        for (int g : gone)
        {
            clips.erase(clips.begin() + g);
            if (g < keep) --newIndex;
        }
        return { true, t, newIndex };
    }

    // Removes a take lane together with its clips; the lanes below move up. Returns false for the only lane.
    inline bool deleteLane(Song& s, int t, int lane)
    {
        if (!validTrack(s, t))
            return false;
        auto& tr = s.tracks[(size_t) t];
        const int n = laneCountOf(tr);
        if (n <= 1 || lane < 0 || lane >= n)
            return false;
        tr.clips.erase(std::remove_if(tr.clips.begin(), tr.clips.end(), [&](const Clip& c) { return c.lane == lane; }), tr.clips.end());
        for (auto& c : tr.clips)
            if (c.lane > lane)
                --c.lane;
        tr.minLanes = std::max(1, std::min(tr.minLanes, n - 1));
        if (lane < (int) tr.laneAuto.size())
            tr.laneAuto.erase(tr.laneAuto.begin() + lane);   // the lanes below move up with their lines
        if (lane < (int) tr.laneSet.size())
            tr.laneSet.erase(tr.laneSet.begin() + lane);
        if (!tr.laneSet.empty())
            tr.laneSet.front().volume = 1.0f;   // (lane 1 has no fader of its own: it is the track's row)
        return true;
    }

    // Deletes several clips at once. Returns false if none existed.
    inline bool deleteClips(Song& s, std::vector<std::pair<int, int>> sel)
    {
        std::sort(sel.begin(), sel.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second > b.second; });   // highest numbers first
        bool any = false;
        for (const auto& p : sel)
            if (validClip(s, p.first, p.second))
            {
                auto& clips = s.tracks[(size_t) p.first].clips;
                clips.erase(clips.begin() + p.second);
                any = true;
            }
        return any;
    }

    // Shifts every note of a track by whole semitones (kept inside 0..127).
    inline bool transposeTrack(Song& s, int t, int semitones)
    {
        if (!validTrack(s, t) || semitones == 0)
            return false;
        for (auto& c : s.tracks[(size_t) t].clips)
            for (auto& n : c.notes)
                n.pitch = std::min(127, std::max(0, n.pitch + semitones));
        return true;
    }

    inline int addTrack(Song& s);

    // Pastes clips copied in another project (each with its track number there; `sources[n]` is that project's track n) at the
    // positions they had. The topmost one goes onto track `onto` and the others keep their distance below it (-1: same track
    // numbers); a track this project lacks is added with the source track's instrument and sound (empty tracks fill a gap, so the
    // distances stay). Clips in the way push the whole group on, as with pasteClips.
    inline std::vector<std::pair<int, int>> pasteFromProject(Song& s, std::vector<std::pair<int, Clip>> group, const std::vector<Track>& sources, int onto = -1)
    {
        int top = maxTracks;
        for (const auto& g : group)
            top = std::min(top, g.first);
        const int shift = validTrack(s, onto) ? onto - top : 0;
        std::vector<int> dressed;   // new tracks that have their source track's settings
        double lo = 1.0e18;
        const int had = (int) s.tracks.size();
        for (auto& g : group)
        {
            lo = std::min(lo, g.second.start);
            const int from = g.first;
            g.first = std::min(g.first + shift, maxTracks - 1);   // (no room for more tracks: the last one)
            while ((int) s.tracks.size() <= g.first && addTrack(s) >= 0) {}   // a gap is filled, so a second paste finds the same tracks
            if (g.first < had || std::find(dressed.begin(), dressed.end(), g.first) != dressed.end())
                continue;
            dressed.push_back(g.first);
            if (from >= 0 && from < (int) sources.size())
            {
                Track tr = sources[(size_t) from];
                tr.clips.clear();
                tr.volumeAuto.clear();   // (volume lines belong to the other song's timeline)
                tr.laneAuto.clear();
                tr.autoSlot = -1;        // gets its own colour here
                for (const auto& other : s.tracks)
                    if (&other != &s.tracks[(size_t) g.first] && other.name == tr.name)
                        tr.name = s.tracks[(size_t) g.first].name;
                s.tracks[(size_t) g.first] = std::move(tr);
            }
        }
        return group.empty() ? std::vector<std::pair<int, int>>() : pasteClips(s, group, lo);
    }

    // Appends a new, empty, numbered track. Returns its index, or -1 when the track limit is reached.
    inline int addTrack(Song& s)
    {
        if ((int) s.tracks.size() >= maxTracks)
            return -1;
        Track tr;
        // The first free number: after deleting a track, names stay unique ("Track 7" never appears twice).
        for (size_t n = s.tracks.size() + 1;; ++n)
        {
            const auto name = "Track " + std::to_string(n);
            bool used = false;
            for (const auto& other : s.tracks)
                used = used || other.name == name;
            if (!used)
            {
                tr.name = name;
                break;
            }
        }
        s.tracks.push_back(std::move(tr));
        return (int) s.tracks.size() - 1;
    }

    inline bool isNovationPlay(const std::string& vstId);
    inline int playTrack(const Song& s);

    // Gives track `to` the instrument of track `from`, with its sound settings (not level, effects, arpeggiator or clips).
    // Novation Play can only be loaded once, so a second track keeps the default instrument.
    inline void copyInstrument(Song& s, int from, int to)
    {
        if (!validTrack(s, from) || !validTrack(s, to) || from == to)
            return;
        const Track& a = s.tracks[(size_t) from];
        if (a.instrument == Instrument::vst && isNovationPlay(a.vstId))
            return;
        Track& b = s.tracks[(size_t) to];
        b.instrument = a.instrument;
        b.cutoff = a.cutoff;
        b.resonance = a.resonance;
        b.env = a.env;
        b.envStash = a.envStash;
        b.vstId = a.vstId;
        b.vstName = a.vstName;
        b.vstState = a.vstState;
        b.drumOrder = a.drumOrder;
    }

    // "Copy sound" / "Paste sound": everything that shapes how a track (lane -1) or one of its lanes sounds.
    struct SoundCopy
    {
        Track track;             // only the sound fields are used; a lane's own settings are already applied
        bool fromLane = false;
        bool lanePanOwn = false; // the lane had a balance of its own
        float lanePan = 0.0f;
    };

    inline SoundCopy copySound(const Song& s, int t, int lane)
    {
        SoundCopy c;
        if (!validTrack(s, t))
            return c;
        c.track = s.tracks[(size_t) t];
        c.track.clips.clear();
        c.track.volumeAuto.clear();
        c.track.laneAuto.clear();
        c.track.laneSet.clear();
        if (lane >= 0)
        {
            const LaneSettings& l = laneSettingsOf(s.tracks[(size_t) t], lane);
            c.fromLane = true;
            if (l.ownSound) { c.track.cutoff = l.cutoff; c.track.resonance = l.resonance; c.track.env = l.env; }
            if (l.ownFx)    c.track.effects = l.effects;
            if (l.ownArp)   c.track.arp = l.arp;
            c.lanePanOwn = l.ownPan;
            c.lanePan = l.pan;
        }
        return c;
    }

    // Onto a track (lane -1) or onto one lane of it. A lane cannot have an instrument of its own, so it takes the rest.
    // False when the instrument could not be taken over (another one on a lane, or a second Novation Play).
    inline bool pasteSound(Song& s, const SoundCopy& c, int t, int lane)
    {
        if (!validTrack(s, t))
            return false;
        Track& b = s.tracks[(size_t) t];
        const Track& a = c.track;
        const bool sameInstrument = a.instrument == b.instrument && (a.instrument != Instrument::vst || a.vstId == b.vstId);
        if (lane >= 0)
        {
            LaneSettings& l = laneSettingsFor(b, lane);
            l.ownSound = true; l.cutoff = a.cutoff; l.resonance = a.resonance; l.env = a.env;
            l.ownArp = true; l.arp = a.arp;
            l.ownPan = c.lanePanOwn; l.pan = c.lanePan;
            if (b.instrument != Instrument::vst)   // (lanes of a plugin track have no effects of their own)
            {
                l.ownFx = true;
                l.effects.clear();
                for (const auto& e : a.effects)
                    if (e.type != EffectType::vst && (int) l.effects.size() < maxEffects)
                        l.effects.push_back(e);
            }
            return sameInstrument;
        }
        bool instrumentTaken = true;
        const int play = playTrack(s);
        if (a.instrument == Instrument::vst && isNovationPlay(a.vstId) && play >= 0 && play != t)
            instrumentTaken = false;
        else
        {
            b.instrument = a.instrument;
            b.vstId = a.vstId;
            b.vstName = a.vstName;
            b.vstState = a.vstState;
            b.drumOrder = a.drumOrder;
            b.envStash = a.envStash;
        }
        b.cutoff = a.cutoff;
        b.resonance = a.resonance;
        b.env = a.env;
        b.patch = a.patch;
        b.effects = a.effects;
        b.arp = a.arp;
        b.volume = a.volume;
        b.pan = c.fromLane && c.lanePanOwn ? c.lanePan : a.pan;
        return instrumentTaken;
    }

    // Makes room on the lanes where `incoming` (track, clip) is about to land: clips in the way move behind it, and the
    // ones they then run into move on as well. Nothing is cut; other lanes and tracks stay.
    inline void makeRoom(Song& s, const std::vector<std::pair<int, Clip>>& incoming)
    {
        for (size_t k = 0; k < incoming.size(); ++k)
        {
            const int t = incoming[k].first, lane = incoming[k].second.lane;
            if (!validTrack(s, t))
                continue;
            bool done = false;   // one pass per track and lane, over the whole stretch the new clips take up there
            for (size_t j = 0; j < k; ++j)
                done = done || (incoming[j].first == t && incoming[j].second.lane == lane);
            if (done)
                continue;
            double lo = 1.0e18, hi = 0.0;
            for (const auto& [t2, c] : incoming)
                if (t2 == t && c.lane == lane)
                {
                    lo = std::min(lo, c.start);
                    hi = std::max(hi, c.start + c.length);
                }
            std::vector<Clip*> behind;
            for (auto& c : s.tracks[(size_t) t].clips)
                if (c.lane == lane && c.start + c.length > lo + 1.0e-9)
                    behind.push_back(&c);
            std::sort(behind.begin(), behind.end(), [](const Clip* a, const Clip* b) { return a->start < b->start; });
            for (Clip* c : behind)
            {
                if (c->start >= hi - 1.0e-9)
                    break;   // there is room from here on
                c->start = hi;
                hi += c->length;
            }
        }
    }

    // Removes a track (the last one cannot be removed).
    inline bool removeTrack(Song& s, int t)
    {
        if (s.tracks.size() <= 1 || !validTrack(s, t))
            return false;
        s.tracks.erase(s.tracks.begin() + t);
        // Sections lose the track (and vanish when it was their only one); those below move up.
        for (auto& sec : s.sections)
        {
            if (sec.firstTrack > t) --sec.firstTrack;
            if (sec.lastTrack >= t) --sec.lastTrack;
            if (sec.firstTrack > sec.lastTrack) sec.name.clear();   // marks it for removal
        }
        s.sections.erase(std::remove_if(s.sections.begin(), s.sections.end(), [](const Section& x) { return x.name.empty(); }), s.sections.end());
        return true;
    }

    // Moves a track to another position in the list (the tracks in between shift by one).
    inline bool moveTrack(Song& s, int from, int to)
    {
        if (!validTrack(s, from) || !validTrack(s, to) || from == to)
            return false;
        Track tr = std::move(s.tracks[(size_t) from]);
        s.tracks.erase(s.tracks.begin() + from);
        s.tracks.insert(s.tracks.begin() + to, std::move(tr));
        auto newIndex = [&](int i) { return i == from ? to : (from < to ? (i > from && i <= to ? i - 1 : i) : (i >= to && i < from ? i + 1 : i)); };
        for (auto& sec : s.sections)   // a section follows its tracks (it covers the range they now span)
        {
            int lo = 1 << 20, hi = -1;
            for (int i = sec.firstTrack; i <= sec.lastTrack; ++i) { lo = std::min(lo, newIndex(i)); hi = std::max(hi, newIndex(i)); }
            sec.firstTrack = lo;
            sec.lastTrack = hi;
        }
        return true;
    }

    // ---- sections (named rectangles over the timeline) ------------------------------------------------------------

    // The rectangle around the highlighted clips (their time span and track span). It may only become a section when every clip inside
    // that rectangle is highlighted: no gaps with clips that are left out.
    inline bool sectionArea(const Song& s, const std::vector<std::pair<int, int>>& sel, Section& out)
    {
        if (sel.empty())
            return false;
        double s0 = 1.0e18, e0 = -1.0;
        int t0 = 1 << 20, t1 = -1;
        for (const auto& p : sel)
        {
            if (!validClip(s, p.first, p.second))
                return false;
            const auto& c = s.tracks[(size_t) p.first].clips[(size_t) p.second];
            s0 = std::min(s0, c.start);
            e0 = std::max(e0, c.start + c.length);
            t0 = std::min(t0, p.first);
            t1 = std::max(t1, p.first);
        }
        for (int t = t0; t <= t1; ++t)
            for (int i = 0; i < (int) s.tracks[(size_t) t].clips.size(); ++i)
            {
                const auto& c = s.tracks[(size_t) t].clips[(size_t) i];
                if (c.start < e0 - 1.0e-9 && c.start + c.length > s0 + 1.0e-9 && std::find(sel.begin(), sel.end(), std::make_pair(t, i)) == sel.end())
                    return false;
            }
        out.start = s0; out.end = e0; out.firstTrack = t0; out.lastTrack = t1;
        return true;
    }

    // Makes a section of the highlighted clips. The name is the first free letter (A, B, C ...). Returns its index, or -1.
    inline std::vector<std::pair<int, int>> clipsInSection(const Song& s, const Section& sec);

    inline std::string freeSectionName(const Song& s)
    {
        for (int n = 0;; ++n)
        {
            std::string name(1, (char) ('A' + n % 26));
            if (n >= 26) name += std::to_string(n / 26 + 1);
            bool used = false;
            for (const auto& o : s.sections) used = used || o.name == name;
            if (!used) return name;
        }
    }

    inline int createSection(Song& s, const std::vector<std::pair<int, int>>& sel)
    {
        Section sec;
        if ((int) s.sections.size() >= maxSections || !sectionArea(s, sel, sec))
            return -1;
        sec.name = freeSectionName(s);
        s.sections.push_back(sec);
        return (int) s.sections.size() - 1;
    }

    // Copies a section and its clips right behind it, as a new section with the next free name (an independent copy).
    // Returns the new section's index, or -1.
    inline int duplicateSection(Song& s, int k)
    {
        if (k < 0 || k >= (int) s.sections.size() || (int) s.sections.size() >= maxSections)
            return -1;
        Section sec = s.sections[(size_t) k];
        const double len = sec.end - sec.start;
        std::vector<std::pair<int, Clip>> copies;
        for (const auto& p : clipsInSection(s, sec))
            copies.emplace_back(p.first, s.tracks[(size_t) p.first].clips[(size_t) p.second]);
        for (auto& [t, c] : copies)
        {
            c.start += len;
            clearLooped(c);
            s.tracks[(size_t) t].clips.push_back(std::move(c));
        }
        sec.start += len;
        sec.end += len;
        sec.collapsed = false;
        sec.name = freeSectionName(s);
        s.sections.push_back(sec);
        return (int) s.sections.size() - 1;
    }

    inline bool deleteSection(Song& s, int i)
    {
        if (i < 0 || i >= (int) s.sections.size())
            return false;
        s.sections.erase(s.sections.begin() + i);
        return true;
    }

    // The clips inside a section's rectangle (all that overlap it in time, on its tracks).
    inline std::vector<std::pair<int, int>> clipsInSection(const Song& s, const Section& sec)
    {
        std::vector<std::pair<int, int>> out;
        for (int t = std::max(0, sec.firstTrack); t <= sec.lastTrack && t < (int) s.tracks.size(); ++t)
            for (int i = 0; i < (int) s.tracks[(size_t) t].clips.size(); ++i)
            {
                const auto& c = s.tracks[(size_t) t].clips[(size_t) i];
                if (c.start < sec.end - 1.0e-9 && c.start + c.length > sec.start + 1.0e-9)
                    out.emplace_back(t, i);
            }
        return out;
    }

    // The section whose clips are exactly these (in any order), else -1: with them highlighted, Loop repeats the section.
    inline int sectionOfClips(const Song& s, std::vector<std::pair<int, int>> clips)
    {
        std::sort(clips.begin(), clips.end());
        if (clips.empty())
            return -1;
        for (int k = 0; k < (int) s.sections.size(); ++k)
        {
            auto in = clipsInSection(s, s.sections[(size_t) k]);
            std::sort(in.begin(), in.end());
            if (in == clips)
                return k;
        }
        return -1;
    }

    // Moves a section and all its clips sideways (never before the song start). Clips landing on others become take lanes later.
    inline bool moveSection(Song& s, int k, double delta)
    {
        if (k < 0 || k >= (int) s.sections.size())
            return false;
        auto& sec = s.sections[(size_t) k];
        const auto sel = clipsInSection(s, sec);
        double minStart = sec.start;
        for (const auto& p : sel)
            minStart = std::min(minStart, s.tracks[(size_t) p.first].clips[(size_t) p.second].start);
        delta = std::max(delta, -minStart);
        if (delta == 0.0)
            return false;
        moveClipsBy(s, sel, delta);
        sec.start += delta;
        sec.end += delta;
        return true;
    }

    // ---- section markers -------------------------------------------------------------------------------------------

    inline double snapMarker(double beat) { return std::max(0.0, std::round(beat * 4.0) / 4.0); }

    // Adds a marker at `beat` (rounded to a quarter). A marker already there is renamed. Returns its index, or -1 (limit reached).
    inline int addMarker(Song& s, double beat, const std::string& name)
    {
        beat = snapMarker(beat);
        for (size_t k = 0; k < s.markers.size(); ++k)
            if (s.markers[k].beat == beat)
            {
                s.markers[k].name = name;
                return (int) k;
            }
        if ((int) s.markers.size() >= maxMarkers)
            return -1;
        size_t at = 0;
        while (at < s.markers.size() && s.markers[at].beat < beat)
            ++at;
        s.markers.insert(s.markers.begin() + (long) at, Marker { beat, name });
        return (int) at;
    }

    inline bool renameMarker(Song& s, int i, const std::string& name)
    {
        if (i < 0 || i >= (int) s.markers.size() || s.markers[(size_t) i].name == name)
            return false;
        s.markers[(size_t) i].name = name;
        return true;
    }

    inline bool deleteMarker(Song& s, int i)
    {
        if (i < 0 || i >= (int) s.markers.size())
            return false;
        s.markers.erase(s.markers.begin() + i);
        return true;
    }

    // Moves a marker to `beat` (rounded to a quarter). Returns its new index, or -1 when nothing changed (another marker is there).
    inline int moveMarker(Song& s, int i, double beat)
    {
        if (i < 0 || i >= (int) s.markers.size())
            return -1;
        beat = snapMarker(beat);
        if (s.markers[(size_t) i].beat == beat)
            return -1;
        for (const auto& m : s.markers)
            if (m.beat == beat)
                return -1;
        Marker m = s.markers[(size_t) i];
        s.markers.erase(s.markers.begin() + i);
        m.beat = beat;
        size_t at = 0;
        while (at < s.markers.size() && s.markers[at].beat < m.beat)
            ++at;
        s.markers.insert(s.markers.begin() + (long) at, std::move(m));
        return (int) at;
    }

    // The section around `beat`: from the marker at or before it to the next marker (or the end of the last clip).
    // Returns false when there is no marker before `beat` or the section is empty.
    inline bool sectionAt(const Song& s, double beat, double& start, double& end, int* markerIndex = nullptr)
    {
        int found = -1;
        for (size_t k = 0; k < s.markers.size(); ++k)
            if (s.markers[k].beat <= beat + 1.0e-9)
                found = (int) k;
        if (found < 0)
            return false;
        start = s.markers[(size_t) found].beat;
        if (found + 1 < (int) s.markers.size())
            end = s.markers[(size_t) found + 1].beat;
        else
        {
            end = start;
            for (const auto& t : s.tracks)
                for (const auto& c : t.clips)
                    end = std::max(end, c.start + c.length);
        }
        if (markerIndex != nullptr)
            *markerIndex = found;
        return end - start >= 1.0;
    }

    // Cuts every clip that crosses `beat` in two (all lanes), so sections start and end on clip borders.
    inline void splitAllAt(Track& tr, int trackIndexForResult, Song& s, double beat)
    {
        for (int i = 0; i < (int) tr.clips.size(); ++i)
        {
            const auto& c = tr.clips[(size_t) i];
            if (beat > c.start + 1.0e-9 && beat < c.start + c.length - 1.0e-9)
                splitClip(s, trackIndexForResult, i, beat);
        }
    }

    // Repeats the section [start, end) `times` more times right after itself. Everything from `end` on (clips, volume lines,
    // markers) moves right by the section length * times. Clips crossing the borders are cut first.
    inline bool repeatSection(Song& s, double start, double end, int times)
    {
        start = snapMarker(start);
        end = snapMarker(end);
        const double len = end - start;
        if (len < 1.0 || times < 1 || times > 16)
            return false;
        const double eps = 1.0e-9;
        for (int t = 0; t < (int) s.tracks.size(); ++t)
        {
            splitAllAt(s.tracks[(size_t) t], t, s, start);
            splitAllAt(s.tracks[(size_t) t], t, s, end);
        }
        for (auto& tr : s.tracks)
        {
            std::vector<Clip> copies;
            for (auto& c : tr.clips)
            {
                if (c.start >= end - eps)
                    c.start += len * times;
                else if (c.start >= start - eps)
                    for (int k = 1; k <= times; ++k)
                    {
                        Clip copy = c;
                        copy.start += len * k;
                        clearLooped(copy);
                        copies.push_back(std::move(copy));
                    }
            }
            for (auto& c : copies)
                tr.clips.push_back(std::move(c));

            auto repeatLine = [&](const std::vector<AutoPoint>& line)
            {
                std::vector<AutoPoint> pts;
                for (auto p : line)
                {
                    if (p.beat >= end)
                    {
                        p.beat += len * times;
                        pts.push_back(p);
                    }
                    else
                    {
                        pts.push_back(p);
                        if (p.beat >= start)
                            for (int k = 1; k <= times; ++k)
                                pts.push_back({ p.beat + len * k, p.value });
                    }
                }
                std::stable_sort(pts.begin(), pts.end(), [](const AutoPoint& a, const AutoPoint& b) { return a.beat < b.beat; });
                return pts;
            };
            tr.volumeAuto = repeatLine(tr.volumeAuto);
            for (auto& line : tr.laneAuto)
                line = repeatLine(line);
            tidyTakes(tr);
        }

        std::vector<Marker> marks;
        for (auto m : s.markers)
        {
            if (m.beat >= end)
                m.beat += len * times;
            else if (m.beat >= start)
                for (int k = 1; k <= times; ++k)
                    marks.push_back({ m.beat + len * k, m.name });
            marks.push_back(m);
        }
        if ((int) marks.size() > maxMarkers)
            marks.resize((size_t) maxMarkers);
        std::stable_sort(marks.begin(), marks.end(), [](const Marker& a, const Marker& b) { return a.beat < b.beat; });
        s.markers = std::move(marks);
        return true;
    }

    // Removes the time range [start, end) from the song: clips are cut at the borders, what lies inside goes away, everything after moves
    // left by the length of the range (clips, volume lines, markers, sections).
    inline bool removeRange(Song& s, double start, double end)
    {
        const double len = end - start, eps = 1.0e-9;
        if (len < 1.0e-6 || start < 0.0)
            return false;
        for (int t = 0; t < (int) s.tracks.size(); ++t)
        {
            splitAllAt(s.tracks[(size_t) t], t, s, start);
            splitAllAt(s.tracks[(size_t) t], t, s, end);
        }
        for (auto& tr : s.tracks)
        {
            tr.clips.erase(std::remove_if(tr.clips.begin(), tr.clips.end(),
                                          [&](const Clip& c) { return c.start >= start - eps && c.start + c.length <= end + eps; }), tr.clips.end());
            for (auto& c : tr.clips)
                if (c.start >= end - eps)
                    c.start -= len;
            auto fixLine = [&](std::vector<AutoPoint>& line)
            {
                std::vector<AutoPoint> pts;
                for (auto p : line)
                {
                    if (p.beat >= end) { p.beat -= len; pts.push_back(p); }
                    else if (p.beat < start) pts.push_back(p);
                }
                line = std::move(pts);
            };
            fixLine(tr.volumeAuto);
            for (auto& line : tr.laneAuto)
                fixLine(line);
            tidyTakes(tr);
        }
        std::vector<Marker> marks;
        for (auto m : s.markers)
        {
            if (m.beat >= end - eps) { m.beat -= len; marks.push_back(m); }
            else if (m.beat <= start + eps) marks.push_back(m);   // (a marker inside the range goes with it)
        }
        s.markers = std::move(marks);
        std::vector<Section> secs;
        for (auto sc : s.sections)
        {
            if (sc.start >= end - eps) { sc.start -= len; sc.end -= len; }
            else if (sc.end > start + eps)   // overlaps the range: it shrinks by what was removed from it
            {
                sc.start = std::min(sc.start, start);
                sc.end = sc.end > end ? sc.end - len : start;
            }
            if (sc.end - sc.start > 0.5)
                secs.push_back(sc);
        }
        s.sections = std::move(secs);
        return true;
    }

    // Novation's Play plugin crashes the app when a second copy is loaded (seen with 1.1.6): only one track gets it.
    inline bool isNovationPlay(const std::string& vstId)   // "VST3-Play-<path hash>-102d974f"
    {
        const std::string head = "VST3-Play-", tail = "-102d974f";
        return vstId.size() >= head.size() + tail.size() && vstId.compare(0, head.size(), head) == 0
               && vstId.compare(vstId.size() - tail.size(), tail.size(), tail) == 0;
    }
    // The first track that plays through Play (-1 = none): the one that gets the copy.
    inline int playTrack(const Song& s)
    {
        for (int t = 0; t < (int) s.tracks.size(); ++t)
            if (s.tracks[(size_t) t].instrument == Instrument::vst && isNovationPlay(s.tracks[(size_t) t].vstId))
                return t;
        return -1;
    }
}
