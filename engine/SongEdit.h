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
    inline Result moveClip(Song& s, int from, int clip, int to, double newStart)
    {
        if (!validClip(s, from, clip) || !validTrack(s, to))
            return {};
        auto& source = s.tracks[(size_t) from].clips;
        Clip moved = std::move(source[(size_t) clip]);
        source.erase(source.begin() + clip);
        auto& target = s.tracks[(size_t) to].clips;
        if (from != to) moved.lane = 0;   // lanes are per track; tidyTakes finds the right one
        moved.start = freeClipStart(target, std::max(0.0, newStart), moved.length, -1, false, moved.lane);
        target.push_back(std::move(moved));
        return { true, to, (int) target.size() - 1 };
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
        copy.start = freeClipStart(clips, copy.start + copy.length, copy.length, -1, true, copy.lane);
        clips.push_back(std::move(copy));
        return { true, t, (int) clips.size() - 1 };
    }

    // Puts a copy of `clip` on a track at `beat` (rounded to a quarter), directly after an existing clip, never on top of one.
    inline Result pasteClip(Song& s, const Clip& clip, int track, double beat)
    {
        if (!validTrack(s, track))
            return {};
        Clip copy = clip;
        copy.start = std::max(0.0, std::round(beat * 4.0) / 4.0);
        auto& clips = s.tracks[(size_t) track].clips;
        copy.lane = 0;
        copy.start = freeClipStart(clips, copy.start, copy.length, -1, true, copy.lane);
        clips.push_back(std::move(copy));
        return { true, track, (int) clips.size() - 1 };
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

        Clip left, right;
        left.lane = right.lane = original.lane;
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

    // Appends a new, empty, numbered track. Returns its index, or -1 when the track limit is reached.
    inline int addTrack(Song& s)
    {
        if ((int) s.tracks.size() >= maxTracks)
            return -1;
        Track tr;
        tr.name = "Track " + std::to_string(s.tracks.size() + 1);
        s.tracks.push_back(std::move(tr));
        return (int) s.tracks.size() - 1;
    }

    // Removes a track (the last one cannot be removed).
    inline bool removeTrack(Song& s, int t)
    {
        if (s.tracks.size() <= 1 || !validTrack(s, t))
            return false;
        s.tracks.erase(s.tracks.begin() + t);
        return true;
    }
}
