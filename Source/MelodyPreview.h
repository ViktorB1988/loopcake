#pragma once

#include <memory>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>
#include "../engine/Core.h"

// Plays one kept melody on its own, through an engine of its own: the project (its tracks, position and playback) is
// not touched. It is mixed into the output beside the project. Plugin instruments are not hosted here.
class MelodyPreview : public juce::AudioSource, private juce::Timer
{
public:
    std::function<void()> onFinished;          // it has played to its end
    std::function<void(double)> onPosition;    // where it is (beats), while it plays

    // `song`: one track with the clip at beat 0.
    void start(std::shared_ptr<const Song> song, double from = 0.0)
    {
        if (song == nullptr || song->tracks.empty() || song->tracks.front().clips.empty())
            return;
        auto fresh = std::make_unique<engine::Core>();
        fresh->prepare(sampleRate);
        fresh->setMetronome(false);
        fresh->applySettings(*song);
        fresh->setSong(song);
        fresh->setPositionBeats(from);
        fresh->setPlaying(true);
        endBeat = song->tracks.front().clips.front().length + song->bpm / 60.0 * 2.0;   // two seconds for it to ring out
        swapIn(fresh);
        startTimerHz(30);
    }

    void stop()
    {
        stopTimer();
        std::unique_ptr<engine::Core> none;
        swapIn(none);
    }

    void prepareToPlay(int, double sr) override
    {
        sampleRate = sr;
        const juce::SpinLock::ScopedLockType sl(lock);
        if (core != nullptr)
            core->prepare(sr);
    }
    void releaseResources() override {}

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        info.clearActiveBufferRegion();
        const juce::SpinLock::ScopedTryLockType sl(lock);
        if (! sl.isLocked() || core == nullptr)
            return;
        float* channels[engine::AudioView::maxChannels];
        const int count = juce::jmin(engine::AudioView::maxChannels, info.buffer->getNumChannels());
        for (int c = 0; c < count; ++c)
            channels[c] = info.buffer->getWritePointer(c, info.startSample);
        core->render(channels, count, info.numSamples, noLive, nullptr);
    }

private:
    void swapIn(std::unique_ptr<engine::Core>& other)   // (the old one is destroyed by the caller, outside the lock)
    {
        const juce::SpinLock::ScopedLockType sl(lock);
        core.swap(other);
    }
    void timerCallback() override
    {
        if (core != nullptr && core->getPositionBeats() < endBeat)
        {
            if (onPosition)
                onPosition(core->getSmoothPositionBeats());
            return;
        }
        stop();
        if (onFinished)
            onFinished();
    }

    juce::SpinLock lock;
    std::unique_ptr<engine::Core> core;   // swapped on the message thread, rendered on the audio thread
    std::vector<engine::MidiEvent> noLive;
    double sampleRate = 44100.0, endBeat = 0.0;
};
