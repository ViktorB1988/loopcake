#pragma once

#include <atomic>
#include <memory>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../engine/Song.h"
#include "../engine/Effects.h"

using engine::Effect;
using engine::makeEffect;

// A hosted VST3 plugin used as an insert effect.
class PluginEffect : public Effect
{
public:
    explicit PluginEffect(std::unique_ptr<juce::AudioPluginInstance> instance) : plugin(std::move(instance)) {}
    ~PluginEffect() override { if (plugin != nullptr) plugin->releaseResources(); }

    void prepare(double sampleRate) override;
    void process(engine::AudioView& view, double bpm) override;
    juce::AudioPluginInstance* getInstance() const { return plugin.get(); }
    std::unique_ptr<juce::AudioPluginInstance> takeInstance() { return std::move(plugin); }   // only once it is out of the chain

    static constexpr int maxBlock = 4096;   // plugins are prepared for blocks up to this size

private:
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    juce::AudioBuffer<float> work;
    juce::MidiBuffer midi;
};
