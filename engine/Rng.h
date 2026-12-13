#pragma once

#include <cstdint>

namespace engine
{
    // Small deterministic random generator (xorshift32); same sequence on every platform.
    struct Rng
    {
        std::uint32_t state = 2463534242u;
        std::uint32_t next()
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return state;
        }
        int nextInt(int n) { return n > 0 ? (int) (next() % (std::uint32_t) n) : 0; }   // 0 .. n-1
    };
}
