#pragma once

#include "MidiEvent.h"
#include "Song.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace engine
{
    // Which clips are audible: highlighted clips play alone; else the tracks soloed by the user; else the track being edited
    // (not while recording); else everything plays.
    struct PlaybackFilter
    {
        const std::vector<std::pair<int, int>>* soloClips = nullptr;   // (track, clip); empty or null = no clip solo
        int soloTrack = -1;                                            // >= 0: only this track
        bool recording = false;
        unsigned soloMask = 0;                                         // bit n: track n is soloed by the user (any bit set: only those tracks play)
        const unsigned* soloLanes = nullptr;                           // per track: bit n = take lane n is soloed (only with soloLanesAny)
        bool soloLanesAny = false;

        bool allows(int track, int clip, int lane = 0) const
        {
            if (soloClips == nullptr || soloClips->empty())
            {
                if (soloMask != 0 || soloLanesAny)
                {
                    if (track < 32 && ((soloMask >> track) & 1u) != 0)
                        return true;
                    return soloLanesAny && soloLanes != nullptr && track < 16 && lane < 32 && ((soloLanes[track] >> lane) & 1u) != 0;
                }
                return soloTrack < 0 || recording || track == soloTrack;
            }
            for (const auto& p : *soloClips)
                if (p.first == track && p.second == clip)
                    return true;
            return false;
        }
    };

    // Appends the song's note events of one track that fall into the block [b0, b1) (in beats): all note-offs first,
    // then all note-ons, so that back-to-back notes retrigger cleanly. `samplesPerBeat` places them inside the block of `n` samples.
    // `restartInside`: playback just started or jumped, so notes already sounding at b0 are started right away.
    inline void scheduleTrack(const Song& song, int track, const PlaybackFilter& filter, double b0, double b1, double samplesPerBeat,
                              int n, bool restartInside, std::vector<MidiEvent>& out, unsigned laneMask = ~0u,
                              bool laneVolumeByVelocity = false)   // lanes without engines of their own (hosted plugin, track arpeggiator)
    {
        const auto& trk = song.tracks[(size_t) track];
        const auto& clips = trk.clips;
        auto offsetOf = [&](double beat) { return std::clamp((int) ((beat - b0) * samplesPerBeat), 0, n - 1); };
        auto relevant = [&](int ci, const Clip& clip)
        {
            return ((laneMask >> clipSlot(trk, ci)) & 1u) != 0 && filter.allows(track, ci, clip.lane) && !clipSilent(song.tracks[(size_t) track], clip) && !(filter.recording && clip.fresh) && !(clip.start + clip.length < b0 || clip.start >= b1);
        };

        for (int ci = 0; ci < (int) clips.size(); ++ci)
        {
            const auto& clip = clips[(size_t) ci];
            if (!relevant(ci, clip))
                continue;
            forEachClipNote(clip, [&](double start, double length, const Note& note)
            {
                if (note.muted)
                    return;
                const double end = start + length;
                if (end >= b0 && end < b1)
                    out.push_back(MidiEvent::noteOff(clip.arp ? 2 : 1, note.pitch, offsetOf(end)));   // (channel 2 marks the notes of clips with ARP, see Core)
            });
        }

        // A clip ends and no other audible clip of the track carries on there: fading sounds are shortened (clipEndReleaseSeconds).
        for (int ci = 0; ci < (int) clips.size(); ++ci)
        {
            const auto& clip = clips[(size_t) ci];
            const double clipEnd = clip.start + clip.length;
            if (!relevant(ci, clip) || clipEnd < b0 || clipEnd >= b1)
                continue;
            bool carriesOn = false;
            for (int cj = 0; cj < (int) clips.size() && !carriesOn; ++cj)
                if (cj != ci && ((laneMask >> clipSlot(trk, cj)) & 1u) != 0 && !clipSilent(song.tracks[(size_t) track], clips[(size_t) cj]) && filter.allows(track, cj, clips[(size_t) cj].lane) && clips[(size_t) cj].start <= clipEnd + 1.0e-6
                    && clips[(size_t) cj].start + clips[(size_t) cj].length > clipEnd + 1.0e-6)
                    carriesOn = true;
            if (!carriesOn)
                out.push_back(MidiEvent::capRelease(1, offsetOf(clipEnd)));
        }

        for (int ci = 0; ci < (int) clips.size(); ++ci)
        {
            const auto& clip = clips[(size_t) ci];
            if (!relevant(ci, clip))
                continue;
            forEachClipNote(clip, [&](double start, double length, const Note& note)
            {
                if (note.muted)
                    return;
                int velocity = std::clamp((int) std::lround(note.velocity * 127.0f), 0, 127);
                const float fader = laneVolumeByVelocity ? laneSettingsOf(trk, clip.lane).volume : 1.0f;
                if (fader != 1.0f)   // (a boost can only make soft notes harder: 127 is the limit)
                {
                    if (fader <= 0.0f)
                        return;
                    velocity = std::clamp((int) std::lround((float) velocity * fader), 1, 127);
                }
                auto on = [&](int at)
                {
                    out.push_back(MidiEvent::noteOn(clip.arp ? 2 : 1, note.pitch, velocity, at));
                    out.back().tone = note.tone;
                };
                if (start >= b0 && start < b1)
                    on(offsetOf(start));
                else if (restartInside && start < b0 && start + length > b0)
                    on(0);   // playback starts inside this note
            });
        }
    }
}
