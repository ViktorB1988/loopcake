#include "Sequencer.h"

void Sequencer::setInstrumentPlugin(int t, std::unique_ptr<juce::AudioPluginInstance> plugin)
{
    if (t < 0 || t >= maxTracks)
        return;
    if (plugin != nullptr)
    {
        plugin->releaseResources();
        plugin->enableAllBuses();
        plugin->setRateAndBufferSizeDetails(getSampleRate(), PluginEffect::maxBlock);
        plugin->prepareToPlay(getSampleRate(), PluginEffect::maxBlock);
    }
    {
        const engine::SpinLock::Scoped sl(fxLock);
        pluginInstr[t].swap(plugin);
    }
    requestRelease();
    // the previous instance (now in `plugin`) is destroyed here, outside the lock
}

void Sequencer::setPluginEffect(int t, int i, std::unique_ptr<juce::AudioPluginInstance> plugin, bool bypass)
{
    std::unique_ptr<Effect> fresh;
    if (plugin != nullptr)
    {
        plugin->enableAllBuses();
        fresh = std::make_unique<PluginEffect>(std::move(plugin));
        fresh->bypass = bypass;
    }
    installEffect(t, i, std::move(fresh), EffectType::vst);
}

std::unique_ptr<juce::AudioPluginInstance> Sequencer::takeInstrumentPlugin(int t)
{
    std::unique_ptr<juce::AudioPluginInstance> taken;
    if (t < 0 || t >= maxTracks)
        return taken;
    {
        const engine::SpinLock::Scoped sl(fxLock);
        pluginInstr[t].swap(taken);
    }
    requestRelease();
    return taken;
}

std::unique_ptr<juce::AudioPluginInstance> Sequencer::takePluginEffect(int t, int i)
{
    const auto effect = takeEffect(t, i);
    if (auto* pe = dynamic_cast<PluginEffect*>(effect.get()))
        return pe->takeInstance();
    return nullptr;
}

juce::AudioPluginInstance* Sequencer::getInstrumentPlugin(int t) const
{
    return t >= 0 && t < maxTracks ? pluginInstr[t].get() : nullptr;
}

juce::AudioPluginInstance* Sequencer::getEffectPlugin(int t, int i) const
{
    if (auto* pe = dynamic_cast<PluginEffect*>(effectAt(t, i)))
        return pe->getInstance();
    return nullptr;
}

namespace
{
    // Conversions between JUCE's MIDI buffer and the engine core's plain events.
    void toEvents(const juce::MidiBuffer& buf, std::vector<engine::MidiEvent>& out)
    {
        out.clear();
        for (const auto meta : buf)
        {
            const int size = meta.numBytes;
            if (size < 1 || size > 3)
                continue;   // system messages are not for the engine
            const auto* d = meta.data;
            out.push_back({ meta.samplePosition, d[0], size > 1 ? d[1] : (juce::uint8) 0, size > 2 ? d[2] : (juce::uint8) 0 });
        }
    }
}

void Sequencer::prepareToPlay(int, double sr)
{
    prepare(sr);
    {
        const engine::SpinLock::Scoped sl(fxLock);
        for (auto& p : pluginInstr)
            if (p != nullptr)
            {
                p->releaseResources();
                p->setRateAndBufferSizeDetails(sr, PluginEffect::maxBlock);
                p->prepareToPlay(sr, PluginEffect::maxBlock);
            }
    }
    pluginWork.setSize(8, PluginEffect::maxBlock);
    collector.reset(sr);
    liveEvents.reserve(512);
}

void Sequencer::getNextAudioBlock(const juce::AudioSourceChannelInfo& info)
{
    info.clearActiveBufferRegion();
    const int n = info.numSamples;

    juce::MidiBuffer live;
    collector.removeNextBlockOfMessages(live, n);
    toEvents(live, liveEvents);

    float* channels[engine::AudioView::maxChannels];
    const int numChannels = juce::jmin(engine::AudioView::maxChannels, info.buffer->getNumChannels());
    for (int c = 0; c < numChannels; ++c)
        channels[c] = info.buffer->getWritePointer(c, info.startSample);

    render(channels, numChannels, n, liveEvents, this);
}

// Hosted VST3 instrument: renders into a work buffer and is mixed into the track.
void Sequencer::renderInstrument(int t, engine::AudioView& audio, const std::vector<engine::MidiEvent>& events, bool allOff)
{
    if (t != lentTrack.load())
        renderPlugin(t, audio, events, allOff);
}

// (Both audio callbacks run one after the other on the device's thread, so they may share the work buffers.)
void Sequencer::renderLent(engine::AudioView& audio, const std::vector<engine::MidiEvent>& events, bool allOff)
{
    const engine::SpinLock::ScopedTry guard(fxLock);
    if (const int t = lentTrack.load(); t >= 0 && t < maxTracks && guard.isLocked())
        renderPlugin(t, audio, events, allOff);
}

void Sequencer::renderPlugin(int t, engine::AudioView& audio, const std::vector<engine::MidiEvent>& events, bool allOff)
{
    const int n = audio.numSamples;
    if (pluginInstr[t] == nullptr || n > PluginEffect::maxBlock)
        return;

    auto& plug = *pluginInstr[t];
    const int used = juce::jmax(audio.numChannels, plug.getTotalNumInputChannels(), plug.getTotalNumOutputChannels());
    if (used > pluginWork.getNumChannels())
        return;

    juce::AudioBuffer<float> view(pluginWork.getArrayOfWritePointers(), used, n);
    view.clear();

    pluginMidi.clear();
    for (const auto& e : events)
        pluginMidi.addEvent(juce::MidiMessage(e.status, e.data1, e.data2), e.pos);
    if (allOff)
    {
        pluginMidi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
        pluginMidi.addEvent(juce::MidiMessage::allSoundOff(1), 0);
    }

    plug.processBlock(view, pluginMidi);

    const int outs = juce::jmax(1, plug.getTotalNumOutputChannels());
    for (int c = 0; c < audio.numChannels; ++c)
    {
        const float* src = view.getReadPointer(juce::jmin(c, outs - 1));
        for (int i = 0; i < n; ++i)
            audio.channel[c][i] += src[i];
    }
}
