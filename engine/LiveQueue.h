#pragma once

#include <algorithm>
#include <cmath>
#include <vector>
#include "MidiEvent.h"

// Live MIDI with timestamps (seconds on the audio clock). The browser has no MidiMessageCollector, so this
// does its job: it keeps events until the block they fall into is rendered and turns the timestamp into a
// sample offset inside that block. A small fixed `latency` delays everything equally, so the spacing between
// notes survives even though the events arrive "late" from the main thread.
namespace engine
{
    class LiveQueue
    {
    public:
        void setLatency(double seconds) { latency = seconds; }
        double getLatency() const { return latency; }

        // `at`: when the event happened, in audio-clock seconds (events at the same time keep their order).
        void push(double at, MidiEvent e)
        {
            Item item { at + latency, e };
            auto it = std::upper_bound(items.begin(), items.end(), item, [](const Item& a, const Item& b) { return a.time < b.time; });
            items.insert(it, item);
            if (items.size() > maxItems)
                items.erase(items.begin());
        }

        // Moves the events that fall into [blockStart, blockStart + n / sampleRate) to `out` (with offsets);
        // events that are already in the past get offset 0.
        void take(double blockStart, int n, double sampleRate, std::vector<MidiEvent>& out)
        {
            out.clear();
            const double blockEnd = blockStart + (double) n / sampleRate;
            size_t used = 0;
            while (used < items.size() && items[used].time < blockEnd)
            {
                MidiEvent e = items[used].event;
                e.pos = std::clamp((int) std::lround((items[used].time - blockStart) * sampleRate), 0, n - 1);
                out.push_back(e);
                ++used;
            }
            items.erase(items.begin(), items.begin() + (std::ptrdiff_t) used);
        }

        void clear() { items.clear(); }
        size_t size() const { return items.size(); }

    private:
        struct Item { double time; MidiEvent event; };
        static constexpr size_t maxItems = 1024;
        std::vector<Item> items;
        double latency = 0.008;
    };
}
