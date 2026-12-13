#pragma once

#include <string>

// Pitch and scale helpers shared by the song model, the piano roll, the timeline and the live input.
// A scale or key lock is a 12-bit mask (bit n set = pitch class n, C = 0, belongs to the scale).
// A "key index" is 0..11 for C..B major and 12..23 for C..B minor.
namespace Music
{
    inline constexpr const char* noteNames[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    inline constexpr int majorSteps[7] = { 0, 2, 4, 5, 7, 9, 11 };
    inline constexpr int minorSteps[7] = { 0, 2, 3, 5, 7, 8, 10 };

    inline int pitchClass(int pitch) { return ((pitch % 12) + 12) % 12; }

    inline bool isBlackKey(int pitch)
    {
        const int pc = pitchClass(pitch);
        return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    }

    inline int scaleMask(int tonic, bool minor)
    {
        int mask = 0;
        for (int k = 0; k < 7; ++k)
            mask |= 1 << ((tonic + (minor ? minorSteps[k] : majorSteps[k])) % 12);
        return mask;
    }

    inline int keyMask(int keyIndex) { return keyIndex < 0 ? 0 : scaleMask(keyIndex % 12, keyIndex >= 12); }

    inline std::string keyName(int tonic, bool minor) { return std::string(noteNames[((tonic % 12) + 12) % 12]) + (minor ? " minor" : " major"); }
    inline std::string keyName(int keyIndex) { return keyName(keyIndex % 12, keyIndex >= 12); }

    inline bool inMask(int mask, int pitch) { return ((mask >> pitchClass(pitch)) & 1) != 0; }

    // The pitch itself if it is in the mask, else the nearest one within `maxDist` semitones (ties go down); the pitch if there is none.
    inline int nearestInMask(int mask, int pitch, int maxDist = 6)
    {
        for (int d = 0; d <= maxDist; ++d)
        {
            const int down = pitch - d, up = pitch + d;
            if (down >= 0 && inMask(mask, down)) return down;
            if (up <= 127 && inMask(mask, up))   return up;
        }
        return pitch;
    }

    // First pitch in the mask that is lo..hi semitones above `from`, or -1.
    inline int nextScaleNote(int mask, int from, int lo, int hi)
    {
        for (int d = lo; d <= hi; ++d)
            if (inMask(mask, from + d)) return from + d;
        return -1;
    }

    // The major or minor key that holds the most weight (weight per pitch class; tonic weight breaks ties).
    inline void detectKey(const double (&weight)[12], int& tonicOut, bool& minorOut)
    {
        double best = -1.0;
        for (int tonic = 0; tonic < 12; ++tonic)
            for (int mode = 0; mode < 2; ++mode)
            {
                const int mask = scaleMask(tonic, mode == 1);
                double score = 0.0;
                for (int pc = 0; pc < 12; ++pc)
                    if ((mask >> pc) & 1) score += weight[pc];
                score += 0.2 * weight[tonic] + (mode == 1 ? 0.05 * weight[tonic] : 0.0);
                if (score > best) { best = score; tonicOut = tonic; minorOut = (mode == 1); }
            }
    }
}
