#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "DrumKit.h"

// The messages of a Novation Launchkey MK4 in DAW mode (Mini 37), from Novation's programmer's reference guide.
// Plain C++ without any device: what arrives on the DAW port becomes an Event, and the numbers for sending are here too.
namespace Launchkey
{
    constexpr int pads = 16;    // 0..7 = top row, 8..15 = bottom row
    constexpr int knobs = 8;
    constexpr int firstKnobCc = 21;

    enum Button { shift = 63, play = 115, record = 117, padUp = 106, padDown = 107, pageRight = 104, func = 105,
                  trackLeft = 103, trackRight = 102 };
    enum Layout { drumLayout = 1, dawLayout = 2 };

    inline int stepPadNote(int i) { return i < 8 ? 96 + i : 112 + i - 8; }        // DAW layout, channel 1
    inline int drumPadNote(int i)                                                  // Drum layout, channel 10
    {
        static const int notes[pads] = { 40, 41, 42, 43, 48, 49, 50, 51, 36, 37, 38, 39, 44, 45, 46, 47 };
        return notes[i];
    }

    enum class Kind { none, stepPad, stepPadUp, drumPad, drumPadUp, knob, button, padLayout };
    struct Event
    {
        Kind kind = Kind::none;
        int index = 0;   // pad 0..15, knob 0..7, button number or layout
        int value = 0;   // velocity, knob position or button down (127) / up (0)
    };

    inline Event parse(int status, int d1, int d2)
    {
        const int type = status & 0xf0, channel = (status & 0x0f) + 1;
        if ((type == 0x90 || type == 0x80) && (channel == 1 || channel == 10))
        {
            const bool down = type == 0x90 && d2 > 0;
            for (int i = 0; i < pads; ++i)
            {
                if (channel == 1 && d1 == stepPadNote(i))
                    return { down ? Kind::stepPad : Kind::stepPadUp, i, down ? d2 : 0 };
                if (channel == 10 && d1 == drumPadNote(i))
                    return { down ? Kind::drumPad : Kind::drumPadUp, i, down ? d2 : 0 };
            }
            return {};
        }
        if (type != 0xb0)
            return {};
        if (channel == 7)
            return d1 == 29 ? Event { Kind::padLayout, d2 == 15 ? (int) drumLayout : d2, 0 } : Event {};   // (15 = drum pads handed to us)
        if (channel == 16 && d1 >= firstKnobCc && d1 < firstKnobCc + knobs)
            return { Kind::knob, d1 - firstKnobCc, d2 };
        if (channel == 15)
            return {};   // knob touched / released
        for (int b : { shift, play, record, padUp, padDown, pageRight, func, trackLeft, trackRight })
            if (d1 == b)
                return { Kind::button, b, d2 };
        return {};
    }

    // The entry of the pads' colour palette (sent as velocity) closest to an 0xRRGGBB colour.
    inline int paletteColour(std::uint32_t rgb)
    {
        static const struct { int index; std::uint32_t rgb; } palette[] = {
            { 5, 0xff6161 }, { 9, 0xffb361 }, { 13, 0xffff61 }, { 21, 0x61ff61 }, { 33, 0x61ffe9 }, { 41, 0x61c7ff },
            { 45, 0x6161ff }, { 49, 0xa161ff }, { 53, 0xff61ff }, { 57, 0xff61c2 } };
        int best = 5;
        long bestDist = 1L << 30;
        for (const auto& p : palette)
        {
            const long r = (long) ((rgb >> 16) & 255) - (long) ((p.rgb >> 16) & 255);
            const long g = (long) ((rgb >> 8) & 255) - (long) ((p.rgb >> 8) & 255);
            const long b = (long) (rgb & 255) - (long) (p.rgb & 255);
            if (r * r + g * g + b * b < bestDist)
            {
                bestDist = r * r + g * g + b * b;
                best = p.index;
            }
        }
        return best;
    }
    constexpr int white = 3, off = 0, faint = 1, red = 5;

    // A step pad: its palette colour and whether it pulses. The playhead's step is white, pulsing red while recording;
    // else the track's colour where there is a beat. Every fourth step (1, 5, 9, 13) marks the way: full colour with a
    // beat and a faint glow without one; beats on the steps between are dimmer.
    struct Light
    {
        int colour = off;
        bool pulse = false;
    };
    inline int dimmed(int colour) { return colour == off ? off : colour + 2; }   // (the palette's darker shade of a bright colour)
    inline Light stepLight(int step, int count, bool playhead, bool recording, bool hasNote, int tint)
    {
        if (playhead)
            return recording ? Light { red, true } : Light { white, false };
        if (step >= count)
            return {};
        const bool marked = step % 4 == 0;
        return { hasNote ? (marked ? tint : dimmed(tint)) : (marked ? faint : off), false };
    }

    // The step sequencer's sound is a drum pad (drums) or semitones above middle C. Stays if the clip has beats of it
    // (or none at all), else the lowest sound that has one, so beats on screen do not leave all pads dark.
    template <typename Notes>
    int soundToShow(const Notes& notes, int sound, bool drums, double clipBeats)
    {
        int lowest = 1000;
        for (const auto& n : notes)
        {
            if (n.start < -1.0e-9 || n.start >= clipBeats - 1.0e-9)
                continue;
            const int s = drums ? drumIndex(n.pitch) : n.pitch - 60;
            if (s == sound)
                return sound;
            lowest = std::min(lowest, s);
        }
        return lowest < 1000 ? lowest : (drums && (sound < 0 || sound >= drumPads) ? 0 : sound);
    }
}
