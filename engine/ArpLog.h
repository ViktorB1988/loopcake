#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>

namespace engine
{
    // What a track's arpeggiators have played lately, so the screen can light a note when it is heard instead of where it was
    // placed. Written by the audio thread only, read by the UI. Times are in frames of the running audio stream.
    class ArpLog
    {
    public:
        static constexpr int size = 128;

        // The arpeggiator starts a note that comes from the held note `pitch` (it may play it octaves higher). Returns its entry.
        int start(int pitch, std::int64_t frame)
        {
            const int i = next;
            next = (next + 1) % size;
            entries[i].off.store(0);   // (nothing matches while the entry is rewritten)
            entries[i].pitch.store(pitch);
            entries[i].on.store(frame);
            entries[i].off.store(open);
            return i;
        }
        void stop(int i, std::int64_t frame) { entries[i].off.store(frame); }

        // How brightly to show that note: 1 while it sounds, then fading to 0 over `fade` frames.
        float level(int pitch, std::int64_t frame, std::int64_t fade) const
        {
            float best = 0.0f;
            for (const auto& e : entries)
            {
                if (e.pitch.load() != pitch || frame < e.on.load())
                    continue;
                const std::int64_t off = e.off.load();
                if (frame < off)
                    return 1.0f;
                if (frame - off < fade)
                    best = std::max(best, 1.0f - (float) (frame - off) / (float) fade);
            }
            return best;
        }
        // The same for all pitches at once (out: 128 levels).
        void levels(std::int64_t frame, std::int64_t fade, float* out) const
        {
            std::fill(out, out + 128, 0.0f);
            for (const auto& e : entries)
            {
                const int pitch = e.pitch.load();
                if (pitch < 0 || pitch > 127 || frame < e.on.load())
                    continue;
                const std::int64_t off = e.off.load();
                if (frame < off)
                    out[pitch] = 1.0f;
                else if (frame - off < fade)
                    out[pitch] = std::max(out[pitch], 1.0f - (float) (frame - off) / (float) fade);
            }
        }
        bool sounded(int pitch, std::int64_t frame) const { return level(pitch, frame, 0) >= 1.0f; }

    private:
        static constexpr std::int64_t open = std::numeric_limits<std::int64_t>::max();
        struct Entry
        {
            std::atomic<int> pitch { -1 };
            std::atomic<std::int64_t> on { 0 }, off { 0 };
        };
        Entry entries[size];
        int next = 0;
    };
}
