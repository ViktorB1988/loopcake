#pragma once

#include <memory>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include "Effects.h"
#include "../engine/Song.h"
#include "../engine/Core.h"

using engine::SynthEngine;
using engine::DrumEngine;
using engine::PianoEngine;
using engine::ToneEngine;
using engine::SynthParams;
using engine::RecEvent;

// The JUCE side of the sequencer: connects the framework-free engine::Core (transport, playback, recording,
// engines, effects, mixing) to the audio device, MIDI input and hosted VST3 plugins.
// The message thread controls it through the Core's atomics and an immutable Song snapshot.
class Sequencer : public juce::AudioSource, public engine::Core, private engine::InstrumentHost
{
public:
    Sequencer() = default;

    // Live MIDI from a controller or the on-screen keys; goes to the armed track.
    void addLiveMidi(juce::MidiMessage m)
    {
        if (m.isNoteOnOrOff())
            trackKey({ 0, m.getRawData()[0], m.getRawData()[1], m.getRawData()[2] });

        if (m.getTimeStamp() == 0.0)   // e.g. auditioned notes: stamp them "now"
            m.setTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001);
        if (auto* other = divertTo.load())
            other->addMessageToQueue(m);
        else
            collector.addMessageToQueue(m);
    }
    // While set, live notes go there instead (the melody recorder).
    std::atomic<juce::MidiMessageCollector*> divertTo { nullptr };

    // Hosted VST3 plugins. The sequencer takes ownership; the old instance is handed back/destroyed on the calling
    // (message) thread. Plugin windows and state access use the raw pointers below, also on the message thread only.
    void setInstrumentPlugin(int track, std::unique_ptr<juce::AudioPluginInstance> plugin);
    void setPluginEffect(int track, int slot, std::unique_ptr<juce::AudioPluginInstance> plugin, bool bypass);
    std::unique_ptr<juce::AudioPluginInstance> takeInstrumentPlugin(int track);              // removes it without destroying it
    std::unique_ptr<juce::AudioPluginInstance> takePluginEffect(int track, int slot);
    juce::AudioPluginInstance* getInstrumentPlugin(int track) const;
    juce::AudioPluginInstance* getEffectPlugin(int track, int slot) const;

    // A track's plugin instrument lent to the melody recorder (-1: none): the project does not run it meanwhile.
    std::atomic<int> lentTrack { -1 };
    void renderLent(engine::AudioView& audio, const std::vector<engine::MidiEvent>& events, bool allOff);   // audio thread

    // --- juce::AudioSource (audio thread)
    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override {}
    void getNextAudioBlock(const juce::AudioSourceChannelInfo&) override;

private:
    void renderInstrument(int track, engine::AudioView& audio, const std::vector<engine::MidiEvent>& events, bool allOff) override;
    void renderPlugin(int track, engine::AudioView& audio, const std::vector<engine::MidiEvent>& events, bool allOff);

    juce::MidiMessageCollector collector;
    std::unique_ptr<juce::AudioPluginInstance> pluginInstr[maxTracks];   // VST3 instrument per track (guarded by fxLock)
    juce::AudioBuffer<float> pluginWork;                                 // audio thread: scratch for plugin instruments
    juce::MidiBuffer pluginMidi;
    std::vector<engine::MidiEvent> liveEvents;
};
