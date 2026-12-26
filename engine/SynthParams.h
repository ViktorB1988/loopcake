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
        // The knob panel's extras (see SoundPatch in Song.h), all off by default.
        std::atomic<float> detune { 0.0f }, spread { 0.0f }, glide { 0.0f };
        std::atomic<float> lfoDelay { 0.0f }, lfoFreq { 0.4f }, lfoAmt { 0.0f };
        std::atomic<float> osc2Level { 0.0f }, osc2Pitch { 0.5f }, osc2Detune { 0.5f };
        std::atomic<float> extra[5] { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f };   // InstrumentExtras.h; -1 = the instrument's standard
        mutable std::atomic<float> lastNote { -1.0f };   // audio thread: where a glide starts from
    };
}
