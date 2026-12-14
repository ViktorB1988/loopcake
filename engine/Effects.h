#pragma once

#include <atomic>
#include <memory>
#include "Audio.h"
#include "Song.h"

namespace engine
{
    // A built-in insert effect. process() runs on the audio thread, the parameters are set from the
    // message thread through the atomics.
    class Effect
    {
    public:
        virtual ~Effect() = default;
        virtual void prepare(double sampleRate) = 0;
        virtual void process(AudioView& buffer, double bpm) = 0;   // processes the whole buffer
        virtual void clearTail() {}   // forget what is still ringing (echoes, reverb): playback was stopped

        std::atomic<float> p[3] { 0.5f, 0.5f, 0.5f };
        std::atomic<bool> bypass { false };
    };

    std::unique_ptr<Effect> makeEffect(EffectType type);   // nullptr for EffectType::none and EffectType::vst
}
