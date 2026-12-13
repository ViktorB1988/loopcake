#include "Sequencer.h"

Sequencer::Sequencer()
{
    song = std::make_shared<const Song>();
    for (int t = 0; t < maxTracks; ++t)
    {
        drums[t].setParams(&synths[t].params);   // volume/mute/tone/decay are shared per track
        pianos[t].setParams(&synths[t].params);
        tones[t].setParams(&synths[t].params);
    }
}

void Sequencer::setSong(std::shared_ptr<const Song> s)
{
    bpm = s->bpm;
    {
        const juce::SpinLock::ScopedLockType sl(songLock);
        song = std::move(s);
    }
    songChanged = true;
}

void Sequencer::setEffect(int t, int i, EffectType type, bool bypass, const float params[3])
{
    if (t < 0 || t >= maxTracks || i < 0 || i >= maxEffects)
        return;

    if (type != effectTypes[t][i])
    {
        auto fresh = makeEffect(type);   // allocate outside the lock
        if (fresh != nullptr)
            fresh->prepare(sampleRate.load());
        {
            const juce::SpinLock::ScopedLockType sl(fxLock);
            effects[t][i].swap(fresh);
        }
        effectTypes[t][i] = type;        // the old effect is destroyed here, outside the lock
    }

    if (auto* e = effects[t][i].get())
    {
        for (int k = 0; k < 3; ++k)
            e->p[k] = params[k];
        e->bypass = bypass;
    }
}

void Sequencer::setInstrumentPlugin(int t, std::unique_ptr<juce::AudioPluginInstance> plugin)
{
    if (t < 0 || t >= maxTracks)
        return;
    if (plugin != nullptr)
    {
        plugin->releaseResources();
        plugin->enableAllBuses();
        plugin->setRateAndBufferSizeDetails(sampleRate.load(), PluginEffect::maxBlock);
        plugin->prepareToPlay(sampleRate.load(), PluginEffect::maxBlock);
    }
    {
        const juce::SpinLock::ScopedLockType sl(fxLock);
        pluginInstr[t].swap(plugin);
    }
    releaseAll = true;
    // the previous instance (now in `plugin`) is destroyed here, outside the lock
}

void Sequencer::setPluginEffect(int t, int i, std::unique_ptr<juce::AudioPluginInstance> plugin, bool bypass)
{
    if (t < 0 || t >= maxTracks || i < 0 || i >= maxEffects)
        return;
    std::unique_ptr<Effect> fresh;
    if (plugin != nullptr)
    {
        plugin->enableAllBuses();
        fresh = std::make_unique<PluginEffect>(std::move(plugin));
        fresh->prepare(sampleRate.load());
        fresh->bypass = bypass;
    }
    {
        const juce::SpinLock::ScopedLockType sl(fxLock);
        effects[t][i].swap(fresh);
    }
    effectTypes[t][i] = effects[t][i] != nullptr ? EffectType::vst : EffectType::none;
}

juce::AudioPluginInstance* Sequencer::getInstrumentPlugin(int t) const
{
    return t >= 0 && t < maxTracks ? pluginInstr[t].get() : nullptr;
}

juce::AudioPluginInstance* Sequencer::getEffectPlugin(int t, int i) const
{
    if (t < 0 || t >= maxTracks || i < 0 || i >= maxEffects)
        return nullptr;
    if (auto* pe = dynamic_cast<PluginEffect*>(effects[t][i].get()))
        return pe->getInstance();
    return nullptr;
}

double Sequencer::getPositionBeats() const
{
    return (double) position.load() / samplesPerBeat();
}

double Sequencer::getSmoothPositionBeats() const
{
    if (!playing.load())
        return getPositionBeats();
    juce::int64 p;
    double stamp;
    do { stamp = blockStampMs.load(); p = blockPos.load(); } while (stamp != blockStampMs.load());
    const double elapsedMs = juce::jlimit(0.0, 60.0, juce::Time::getMillisecondCounterHiRes() - stamp);
    return ((double) p + elapsedMs * 0.001 * sampleRate.load()) / samplesPerBeat();
}

void Sequencer::setPositionBeats(double beats)
{
    position = (juce::int64) std::llround(beats * samplesPerBeat());
    jumped = true;
}

void Sequencer::drainRecorded(std::vector<RecEvent>& dest)
{
    int s1, n1, s2, n2;
    fifo.prepareToRead(fifo.getNumReady(), s1, n1, s2, n2);
    for (int i = 0; i < n1; ++i) dest.push_back(fifoData[(size_t) (s1 + i)]);
    for (int i = 0; i < n2; ++i) dest.push_back(fifoData[(size_t) (s2 + i)]);
    fifo.finishedRead(n1 + n2);
}

void Sequencer::pushRecorded(juce::int64 samplePos, const juce::MidiMessage& m)
{
    int s1, n1, s2, n2;
    fifo.prepareToWrite(1, s1, n1, s2, n2);
    if (n1 > 0)
    {
        auto& e = fifoData[(size_t) s1];
        e.samplePos = samplePos;
        const int size = juce::jmin(3, m.getRawDataSize());
        for (int i = 0; i < 3; ++i)
            e.data[i] = i < size ? m.getRawData()[i] : 0;
        fifo.finishedWrite(1);
    }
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
                continue;   // system messages are not for the arpeggiator
            const auto* d = meta.data;
            out.push_back({ meta.samplePosition, d[0], size > 1 ? d[1] : (juce::uint8) 0, size > 2 ? d[2] : (juce::uint8) 0 });
        }
    }

    void addEvents(juce::MidiBuffer& buf, const std::vector<engine::MidiEvent>& events)
    {
        for (const auto& e : events)
            buf.addEvent(juce::MidiMessage(e.status, e.data1, e.data2), e.pos);
    }
}

void Sequencer::prepareToPlay(int, double sr)
{
    sampleRate = sr;
    for (auto& s : synths)
        s.prepare(sr);
    for (auto& d : drums)
        d.prepare(sr);
    for (auto& p : pianos)
        p.prepare(sr);
    for (auto& tn : tones)
        tn.prepare(sr);
    {
        const juce::SpinLock::ScopedLockType sl(fxLock);
        for (auto& chain : effects)
            for (auto& e : chain)
                if (e != nullptr)
                    e->prepare(sr);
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
    trackEvents.reserve(512); eventsIn.reserve(512); eventsOut.reserve(512); songEvents.reserve(4096);
}

void Sequencer::killVoices()
{
    for (auto& syn : synths)
        syn.hardOff();
    for (auto& d : drums)
        d.allNotesOff();
    for (auto& p : pianos)
        p.hardOff();
    for (auto& tn : tones)
        tn.hardOff();
}

void Sequencer::getNextAudioBlock(const juce::AudioSourceChannelInfo& info)
{
    info.clearActiveBufferRegion();
    const int n = info.numSamples;
    const double sr = sampleRate.load();

    juce::MidiBuffer live;
    collector.removeNextBlockOfMessages(live, n);

    const bool isPlaying = playing.load();
    const bool isRecording = recording.load();
    const bool justStarted = isPlaying && !wasPlaying;
    const bool jumpedNow = jumped.exchange(false);   // the position was moved: notes that sound at the new position must start

    const bool panic = releaseAll.exchange(false);
    bool vstOff = false;   // hosted plugins get all-notes-off when a stop begins and again when it ends
    if (wasPlaying && !isPlaying && !stopFade.active())
    {
        vstOff = true;
        stopFade.begin((int) (0.06 * sr));   // stop: fade out over 60 ms, then cut the voices
    }
    if (stopFade.endsWithin(n))
        vstOff = true;
    const bool silence = panic || (songChanged.exchange(false) && isPlaying) || (jumpedNow && isPlaying) || (justStarted && stopFade.active());
    if (justStarted)
        stopFade.cancel();
    if (silence)
    {
        for (auto& syn : synths)
            syn.allNotesOff();
        for (auto& d : drums)
            d.allNotesOff();
        for (auto& p : pianos)
            p.allNotesOff();
        for (auto& tn : tones)
            tn.allNotesOff();
    }
    wasPlaying = isPlaying;

    std::shared_ptr<const Song> s;
    {
        const juce::SpinLock::ScopedLockType sl(songLock);
        s = song;
    }

    // Live MIDI goes to the armed track; recorded notes go to their own tracks.
    for (auto& b : trackMidi)
        b.clear();
    const int numTracks = juce::jmin((int) s->tracks.size(), maxTracks);
    if (armedTrack.load() >= 0)
        trackMidi[juce::jmin(armedTrack.load(), maxTracks - 1)].addEvents(live, 0, n, 0);

    engine::ClickTriggers clicks;

    if (isPlaying)
    {
        const double spb = 60.0 / s->bpm * sr;
        const juce::int64 pos = position.load();
        const double b0 = (double) pos / spb;
        const double b1 = (double) (pos + n) / spb;
        if (isRecording)
        {
            for (const auto meta : live)
            {
                const auto m = meta.getMessage();
                if (m.isNoteOnOrOff())
                    pushRecorded(pos + meta.samplePosition, m);
            }
        }

        std::shared_ptr<const std::vector<std::pair<int, int>>> solo;
        {
            const juce::SpinLock::ScopedLockType sl(soloLock);
            solo = soloSet;
        }
        const engine::PlaybackFilter filter { solo.get(), soloTrackIdx.load(), isRecording };   // highlighted clips / track play alone

        // Song playback: note-offs first so that back-to-back notes retrigger cleanly.
        for (int t = 0; t < numTracks; ++t)
        {
            songEvents.clear();
            engine::scheduleTrack(*s, t, filter, b0, b1, spb, n, justStarted || jumpedNow, songEvents);
            addEvents(trackMidi[t], songEvents);
        }

        if (engine::computeClicks(b0, b1, spb, n, countInEnd.load(), metronome.load(), clickStep.load(), clicks))
            countInEnd = -1.0e9;   // count-in is over
    }

    // Arpeggiators: turn the notes that arrive for a track into a stepped pattern before the instrument sees them.
    {
        const double spbArp = 60.0 / s->bpm * sr;
        const double clock = isPlaying ? (double) position.load() : freeClock;
        for (int t = 0; t < numTracks; ++t)
        {
            const auto& cfg = s->tracks[(size_t) t].arp;
            if (cfg.on || arp[t].wasOn)
            {
                toEvents(trackMidi[t], eventsIn);
                arp[t].process(eventsIn, eventsOut, n, cfg, clock, spbArp * arpStepBeats(cfg.rate), silence);
                trackMidi[t].clear();
                addEvents(trackMidi[t], eventsOut);
            }
        }
        if (!isPlaying)
            freeClock += n;
    }

    // Every track's synth renders into a scratch buffer, then is mixed in with its level.
    // All synths run (not only the used ones) so that tails of removed tracks die out.
    const int outChannels = info.buffer->getNumChannels();
    scratch.setSize(outChannels, n, false, false, true);

    // Effects are skipped for this block in the rare case that the message thread is swapping one in.
    const juce::SpinLock::ScopedTryLockType fxGuard(fxLock);

    for (int t = 0; t < maxTracks; ++t)
    {
        scratch.clear();
        // All engines run so that tails of a replaced instrument die out; only the chosen one gets the notes.
        const auto chosen = (Instrument) instrument[t].load();
        toEvents(trackMidi[t], trackEvents);
        engine::AudioView engView;
        engView.numChannels = juce::jmin(engine::AudioView::maxChannels, outChannels);
        engView.numSamples = n;
        for (int c = 0; c < engView.numChannels; ++c)
            engView.channel[c] = scratch.getWritePointer(c);
        synths[t].render(engView, chosen == Instrument::synth ? trackEvents : emptyEvents, 0, n);
        drums[t].render(engView, chosen == Instrument::drums ? trackEvents : emptyEvents, 0, n);
        pianos[t].render(engView, chosen == Instrument::piano ? trackEvents : emptyEvents, 0, n);
        if (isToneInstrument(chosen))
            tones[t].setKind(chosen);
        tones[t].render(engView, isToneInstrument(chosen) ? trackEvents : emptyEvents, 0, n);

        // Hosted VST3 instrument: renders into a work buffer and is mixed into the track.
        if (fxGuard.isLocked() && chosen == Instrument::vst && pluginInstr[t] != nullptr && n <= PluginEffect::maxBlock)
        {
            auto& plug = *pluginInstr[t];
            const int used = juce::jmax(outChannels, plug.getTotalNumInputChannels(), plug.getTotalNumOutputChannels());
            if (used <= pluginWork.getNumChannels())
            {
                juce::AudioBuffer<float> view(pluginWork.getArrayOfWritePointers(), used, n);
                view.clear();
                if (silence || vstOff)
                {
                    trackMidi[t].addEvent(juce::MidiMessage::allNotesOff(1), 0);
                    trackMidi[t].addEvent(juce::MidiMessage::allSoundOff(1), 0);
                }
                plug.processBlock(view, trackMidi[t]);
                const int outs = juce::jmax(1, plug.getTotalNumOutputChannels());
                for (int c = 0; c < outChannels; ++c)
                    scratch.addFrom(c, 0, view, juce::jmin(c, outs - 1), 0, n);
            }
        }

        // Insert effects, in order, before the level and mute.
        if (fxGuard.isLocked())
            for (auto& e : effects[t])
                if (e != nullptr && !e->bypass.load())
                    e->process(engView, s->bpm);

        const auto g = engine::trackGain(t < numTracks ? &s->tracks[(size_t) t] : nullptr, synths[t].params.volume.load(), synths[t].params.mute.load(),
                                         (double) position.load(), n, isPlaying, sr, s->bpm);
        const float gain0 = g.start, gain1 = g.end;
        {
            float blockPeak = 0.0f;
            for (int c = 0; c < juce::jmin(2, outChannels); ++c)
                blockPeak = juce::jmax(blockPeak, scratch.getMagnitude(c, 0, n));
            blockPeak *= g.loudest;
            float cur = trackPeak[t].load();
            while (blockPeak > cur && !trackPeak[t].compare_exchange_weak(cur, blockPeak)) {}
        }
        const float pan = synths[t].params.pan.load();   // balance: the centre stays at full level
        for (int c = 0; c < outChannels; ++c)
        {
            const float side = engine::panSide(c, pan);
            info.buffer->addFromWithRamp(c, info.startSample, scratch.getReadPointer(c), n, gain0 * side, gain1 * side);
        }
    }

    // Master level (the metronome stays outside it) and master meter.
    {
        const float mg = masterVolume.load();
        if (stopFade.active())
        {
            float g0 = 1.0f, g1 = 1.0f;
            const bool over = stopFade.step(n, g0, g1);
            for (int c = 0; c < outChannels; ++c)
                info.buffer->applyGainRamp(c, info.startSample, n, g0, g1);
            if (over)
                killVoices();   // silent by now: nothing is left to ring on
        }
        float peak = 0.0f;
        for (int c = 0; c < outChannels; ++c)
        {
            info.buffer->applyGain(c, info.startSample, n, mg);
            if (c < 2)
                peak = juce::jmax(peak, info.buffer->getMagnitude(c, info.startSample, n));
        }
        float cur = masterPeak.load();
        while (peak > cur && !masterPeak.compare_exchange_weak(cur, peak)) {}
    }

    // Metronome click (engine/Metronome.h): added on top of the master level.
    if (clicks.count > 0 || click.active())
    {
        const int channels = info.buffer->getNumChannels();
        for (int i = 0; i < n; ++i)
        {
            for (int k = 0; k < clicks.count; ++k)
                if (clicks.pos[k] == i)
                    click.trigger(clicks.accent[k]);

            if (click.active())
            {
                const float v = click.tick(sr);
                for (int c = 0; c < channels; ++c)
                    info.buffer->addSample(c, info.startSample + i, v);
            }
        }
    }

    if (isPlaying)
    {
        blockPos = position.load();
        blockStampMs = juce::Time::getMillisecondCounterHiRes();
        position += n;
    }
}
