#include "Effects.h"

// ---------------------------------------------------------------- VST3 effect

void PluginEffect::prepare(double sampleRate)
{
    if (plugin == nullptr)
        return;
    plugin->releaseResources();
    plugin->setRateAndBufferSizeDetails(sampleRate, maxBlock);
    plugin->prepareToPlay(sampleRate, maxBlock);
    work.setSize(juce::jmax(8, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), maxBlock);
}

void PluginEffect::process(engine::AudioView& channelsView, double)
{
    juce::AudioBuffer<float> buffer(channelsView.channel, channelsView.numChannels, channelsView.numSamples);
    const int n = buffer.getNumSamples();
    const int channels = buffer.getNumChannels();
    if (plugin == nullptr || n > maxBlock || work.getNumChannels() == 0)
        return;

    const int used = juce::jmax(channels, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels());
    if (used > work.getNumChannels())
        return;

    juce::AudioBuffer<float> view(work.getArrayOfWritePointers(), used, n);
    view.clear();
    for (int c = 0; c < juce::jmin(channels, used); ++c)
        view.copyFrom(c, 0, buffer, c, 0, n);

    midi.clear();
    plugin->processBlock(view, midi);

    const int outs = juce::jmax(1, plugin->getTotalNumOutputChannels());
    for (int c = 0; c < channels; ++c)
        buffer.copyFrom(c, 0, view, juce::jmin(c, outs - 1), 0, n);
}
