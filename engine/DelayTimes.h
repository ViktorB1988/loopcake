#pragma once

#include <algorithm>

// Delay time steps in beats: 1/16, 1/8, dotted 1/8, 1/4, dotted 1/4, 1/2 note.
namespace engine
{
    inline int delayIndex(float p)       { return std::min(5, (int) (p * 6.0f)); }
    inline double delayBeats(int index)  { static const double beats[] = { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 }; return beats[index]; }
}
