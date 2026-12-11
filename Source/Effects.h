#pragma once

#include <atomic>
#include <memory>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Song.h"

// A built-in insert effect. process() runs on the audio thread, the parameters are set from the
// message thread through the atomics.
class Effect
{
public:
    virtual ~Effect() = default;
    virtual void prepare(double sampleRate) = 0;
    virtual void process(juce::AudioBuffer<float>& buffer, double bpm) = 0;   // processes the whole buffer

    std::atomic<float> p[3] { 0.5f, 0.5f, 0.5f };
    std::atomic<bool> bypass { false };
};

std::unique_ptr<Effect> makeEffect(EffectType type);   // nullptr for EffectType::none and EffectType::vst

// A hosted VST3 plugin used as an insert effect.
class PluginEffect : public Effect
{
public:
    explicit PluginEffect(std::unique_ptr<juce::AudioPluginInstance> instance) : plugin(std::move(instance)) {}
    ~PluginEffect() override { if (plugin != nullptr) plugin->releaseResources(); }

    void prepare(double sampleRate) override;
    void process(juce::AudioBuffer<float>& buffer, double bpm) override;
    juce::AudioPluginInstance* getInstance() const { return plugin.get(); }

    static constexpr int maxBlock = 4096;   // plugins are prepared for blocks up to this size

private:
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    juce::AudioBuffer<float> work;
    juce::MidiBuffer midi;
};
