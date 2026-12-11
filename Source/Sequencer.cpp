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
    const bool silence = panic || (wasPlaying && !isPlaying) || (songChanged.exchange(false) && isPlaying) || (jumpedNow && isPlaying);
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
    trackMidi[juce::jmin(armedTrack.load(), maxTracks - 1)].addEvents(live, 0, n, 0);

    int triggers[8];
    bool accents[8];
    int numTriggers = 0;

    if (isPlaying)
    {
        const double spb = 60.0 / s->bpm * sr;
        const juce::int64 pos = position.load();
        const double b0 = (double) pos / spb;
        const double b1 = (double) (pos + n) / spb;
        auto offsetOf = [&](double beat) { return juce::jlimit(0, n - 1, (int) ((beat - b0) * spb)); };

        if (isRecording)
        {
            for (const auto meta : live)
            {
                const auto m = meta.getMessage();
                if (m.isNoteOnOrOff())
                    pushRecorded(pos + meta.samplePosition, m);
            }
        }

        // Song playback: note-offs first so that back-to-back notes retrigger cleanly.
        for (int t = 0; t < numTracks; ++t)
            for (auto& clip : s->tracks[(size_t) t].clips)
            {
                if (clip.start + clip.length < b0 || clip.start >= b1)
                    continue;
                forEachClipNote(clip, [&](double start, double length, const Note& note)
                {
                    const double end = start + length;
                    if (end >= b0 && end < b1)
                        trackMidi[t].addEvent(juce::MidiMessage::noteOff(1, note.pitch), offsetOf(end));
                });
            }

        for (int t = 0; t < numTracks; ++t)
            for (auto& clip : s->tracks[(size_t) t].clips)
            {
                if (clip.start + clip.length < b0 || clip.start >= b1)
                    continue;
                forEachClipNote(clip, [&](double start, double length, const Note& note)
                {
                    if (start >= b0 && start < b1)
                        trackMidi[t].addEvent(juce::MidiMessage::noteOn(1, note.pitch, note.velocity), offsetOf(start));
                    else if ((justStarted || jumpedNow) && start < b0 && start + length > b0)
                        trackMidi[t].addEvent(juce::MidiMessage::noteOn(1, note.pitch, note.velocity), 0);   // playback starts inside this note
                });
            }

        const double ciEnd = countInEnd.load();
        const bool counting = b0 < ciEnd;
        if (counting)
        {
            // Three clicks leading up to the recording start, whether or not the metronome is on.
            for (int k = 3; k >= 1 && numTriggers < 8; --k)
            {
                const double cb = ciEnd - k;
                if (cb >= b0 && cb < b1)
                {
                    triggers[numTriggers] = offsetOf(cb);
                    accents[numTriggers] = (k == 3);
                    ++numTriggers;
                }
            }
        }
        else if (ciEnd > -1.0e8)
        {
            countInEnd = -1.0e9;   // count-in is over
        }

        if (metronome.load() && !counting)
        {
            for (auto b = (juce::int64) std::ceil(b0); (double) b < b1 && numTriggers < 8; ++b)
            {
                triggers[numTriggers] = offsetOf((double) b);
                accents[numTriggers] = (((b % 4) + 4) % 4) == 0;
                ++numTriggers;
            }
        }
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
        synths[t].render(scratch, chosen == Instrument::synth ? trackMidi[t] : emptyMidi, 0, n);
        drums[t].render(scratch, chosen == Instrument::drums ? trackMidi[t] : emptyMidi, 0, n);
        pianos[t].render(scratch, chosen == Instrument::piano ? trackMidi[t] : emptyMidi, 0, n);
        if (isToneInstrument(chosen))
            tones[t].setKind(chosen);
        tones[t].render(scratch, isToneInstrument(chosen) ? trackMidi[t] : emptyMidi, 0, n);

        // Hosted VST3 instrument: renders into a work buffer and is mixed into the track.
        if (fxGuard.isLocked() && chosen == Instrument::vst && pluginInstr[t] != nullptr && n <= PluginEffect::maxBlock)
        {
            auto& plug = *pluginInstr[t];
            const int used = juce::jmax(outChannels, plug.getTotalNumInputChannels(), plug.getTotalNumOutputChannels());
            if (used <= pluginWork.getNumChannels())
            {
                juce::AudioBuffer<float> view(pluginWork.getArrayOfWritePointers(), used, n);
                view.clear();
                if (silence)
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
                    e->process(scratch, s->bpm);

        const float gain = synths[t].params.mute.load() ? 0.0f : synths[t].params.volume.load();
        {
            float blockPeak = 0.0f;
            for (int c = 0; c < juce::jmin(2, outChannels); ++c)
                blockPeak = juce::jmax(blockPeak, scratch.getMagnitude(c, 0, n));
            blockPeak *= gain;
            float cur = trackPeak[t].load();
            while (blockPeak > cur && !trackPeak[t].compare_exchange_weak(cur, blockPeak)) {}
        }
        const float pan = synths[t].params.pan.load();   // balance: the centre stays at full level
        for (int c = 0; c < outChannels; ++c)
        {
            const float side = c == 0 ? juce::jmin(1.0f, 1.0f - pan) : c == 1 ? juce::jmin(1.0f, 1.0f + pan) : 1.0f;
            info.buffer->addFrom(c, info.startSample, scratch, c, 0, n, gain * side);
        }
    }

    // Master level (the metronome stays outside it) and master meter.
    {
        const float mg = masterVolume.load();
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

    // Metronome click: short decaying sine burst, higher on the first beat of a bar.
    if (numTriggers > 0 || clickPos >= 0)
    {
        const int channels = info.buffer->getNumChannels();
        const int clickLength = (int) (0.06 * sr);
        for (int i = 0; i < n; ++i)
        {
            for (int t = 0; t < numTriggers; ++t)
                if (triggers[t] == i)
                {
                    clickPos = 0;
                    clickFreq = accents[t] ? 1600.0 : 1000.0;
                }

            if (clickPos >= 0)
            {
                const double env = std::exp(-clickPos / (0.008 * sr));
                const float v = (float) (std::sin(juce::MathConstants<double>::twoPi * clickFreq * clickPos / sr) * env * 0.3);
                for (int c = 0; c < channels; ++c)
                    info.buffer->addSample(c, info.startSample + i, v);
                if (++clickPos > clickLength)
                    clickPos = -1;
            }
        }
    }

    if (isPlaying)
        position += n;
}
