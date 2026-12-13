#pragma once

#include <atomic>

// Parameters shared between the UI/MIDI thread and the audio voices (normalised 0..1).
namespace engine
{
    struct SynthParams
    {
        std::atomic<float> cutoff { 0.65f };
        std::atomic<float> resonance { 0.1f };
        std::atomic<float> volume { 0.8f };   // track level
        std::atomic<float> pan { 0.0f };      // -1 left .. +1 right
        std::atomic<bool> mute { false };
        std::atomic<bool> envCustom { false };   // envelope override (see Env in Song.h)
        std::atomic<float> envA { 0.01f }, envD { 0.2f }, envS { 0.7f }, envR { 0.3f };
    };
}
