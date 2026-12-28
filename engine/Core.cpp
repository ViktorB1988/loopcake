#include "Core.h"
#include "InstrumentExtras.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace engine
{
Core::Core()
{
    song = std::make_shared<const Song>();
    for (int t = 0; t < maxTracks; ++t)
    {
        drums[t].setParams(&synths[t].params);   // volume/mute/tone/decay are shared per track
        pianos[t].setParams(&synths[t].params);
        tones[t].setParams(&synths[t].params);
    }
}

double Core::nowMs()
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void Core::trackKey(const MidiEvent& e)
{
    if (e.isNoteOn())
    {
        heldVelocity[e.note() & 127] = (float) e.velocity() * (1.0f / 127.0f);
        held[(e.note() & 127) >> 6].fetch_or(1ull << (e.note() & 63));
    }
    else if (e.isNoteOff())
        held[(e.note() & 127) >> 6].fetch_and(~(1ull << (e.note() & 63)));
}

void Core::ensureLaneSets(const Song& s)
{
    for (int t = 0; t < (int) s.tracks.size() && t < maxTracks; ++t)
        for (int l = 0; l < maxLaneSets; ++l)
            if (slotHasEngines(s.tracks[(size_t) t], l) && laneSets[t][l].load() == nullptr)
            {
                auto set = std::make_unique<LaneSet>();
                set->synth.prepare(sampleRate.load());
                set->drum.prepare(sampleRate.load());
                set->piano.prepare(sampleRate.load());
                set->tone.prepare(sampleRate.load());
                laneSets[t][l].store(set.get());
                laneSetStore[t][l] = std::move(set);   // (never freed while running: the audio thread may be using it)
            }
}

void Core::setSong(std::shared_ptr<const Song> s, bool keepVoices)
{
    ensureLaneSets(*s);
    bpm = s->bpm;
    {
        SpinLock::Scoped sl(songLock);
        song = std::move(s);
    }
    if (!keepVoices)
        songChanged = true;
}

void Core::applyTrackSettings(const Song& src)
{
    for (int t = 0; t < maxTracks; ++t)
    {
        auto& p = synths[t].params;
        const Track tr = t < (int) src.tracks.size() ? src.tracks[(size_t) t] : Track();
        p.cutoff = tr.cutoff;
        p.resonance = tr.resonance;
        p.volume = tr.volume;
        p.pan = tr.pan;
        p.mute = tr.mute;
        p.envCustom = tr.env.custom;
        p.envA = tr.env.attack;
        p.envD = tr.env.decay;
        p.envS = tr.env.sustain;
        p.envR = tr.env.release;
        p.detune = tr.patch.detune; p.spread = tr.patch.spread; p.glide = tr.patch.glide;
        p.lfoDelay = tr.patch.lfoDelay; p.lfoFreq = tr.patch.lfoFreq; p.lfoAmt = tr.patch.lfoAmt;
        p.osc2Level = tr.patch.osc2Level; p.osc2Pitch = tr.patch.osc2Pitch; p.osc2Detune = tr.patch.osc2Detune;
        for (int k = 0; k < numSoundExtras; ++k)
            p.extra[k] = extras::value(tr, k);
        setInstrument(t, tr.instrument);
        {
            SpinLock::Scoped sl(eqLock);
            eqSet[t] = tr.eq;
        }
    }
    masterVolume = src.masterVolume;
}

void Core::applyEffects(const Song& src)
{
    const float none[3] = { 0.0f, 0.0f, 0.0f };
    for (int t = 0; t < maxTracks; ++t)
        for (int i = 0; i < maxEffects; ++i)
        {
            const EffectSlot* slot = (t < (int) src.tracks.size() && i < (int) src.tracks[(size_t) t].effects.size())
                                         ? &src.tracks[(size_t) t].effects[(size_t) i] : nullptr;
            if (slot != nullptr)
            {
                if (slot->type != EffectType::vst)
                    setEffect(t, i, slot->type, slot->bypass, slot->p);
            }
            else if (effectTypes[t][i] != EffectType::vst)
                setEffect(t, i, EffectType::none, false, none);
        }
    applyLaneEffects(src);
}

// The own effects of take lanes (built-in ones only).
void Core::applyLaneEffects(const Song& src)
{
    ensureLaneSets(src);
    for (int t = 0; t < maxTracks; ++t)
        for (int l = 0; l < maxLaneSets; ++l)
        {
            auto* ls = laneSets[t][l].load();
            if (ls == nullptr)
                continue;
            const SlotCfg cfg = t < (int) src.tracks.size() ? slotCfg(src.tracks[(size_t) t], l) : SlotCfg();
            for (int i = 0; i < maxEffects; ++i)
            {
                const EffectSlot* slot = cfg.ownFx && cfg.effects != nullptr && i < (int) cfg.effects->size() && (*cfg.effects)[(size_t) i].type != EffectType::vst
                                             ? &(*cfg.effects)[(size_t) i] : nullptr;
                const EffectType type = slot != nullptr ? slot->type : EffectType::none;
                if (type != ls->fxType[i])
                {
                    auto fresh = makeEffect(type);
                    if (fresh != nullptr)
                        fresh->prepare(sampleRate.load());
                    {
                        SpinLock::Scoped sl(fxLock);
                        ls->fx[i].swap(fresh);
                    }
                    ls->fxType[i] = type;
                }
                if (auto* e = ls->fx[i].get())
                {
                    for (int k = 0; k < 3; ++k)
                        e->p[k] = slot->p[k];
                    e->bypass = slot->bypass;
                }
            }
        }
}

void Core::applySettings(const Song& src)
{
    applyTrackSettings(src);
    applyEffects(src);
}

void Core::setSolo(std::vector<std::pair<int, int>> clips)
{
    auto p = std::make_shared<const std::vector<std::pair<int, int>>>(std::move(clips));
    SpinLock::Scoped sl(soloLock);
    soloSet = std::move(p);
}

void Core::setEffect(int t, int i, EffectType type, bool bypass, const float params[3])
{
    if (t < 0 || t >= maxTracks || i < 0 || i >= maxEffects)
        return;

    if (type != effectTypes[t][i])
    {
        auto fresh = makeEffect(type);   // allocate outside the lock
        if (fresh != nullptr)
            fresh->prepare(sampleRate.load());
        {
            SpinLock::Scoped sl(fxLock);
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

void Core::installEffect(int t, int i, std::unique_ptr<Effect> fresh, EffectType type)
{
    if (t < 0 || t >= maxTracks || i < 0 || i >= maxEffects)
        return;
    if (fresh != nullptr)
        fresh->prepare(sampleRate.load());
    {
        SpinLock::Scoped sl(fxLock);
        effects[t][i].swap(fresh);
    }
    effectTypes[t][i] = effects[t][i] != nullptr ? type : EffectType::none;
}

std::unique_ptr<Effect> Core::takeEffect(int t, int i)
{
    std::unique_ptr<Effect> taken;
    if (t < 0 || t >= maxTracks || i < 0 || i >= maxEffects)
        return taken;
    SpinLock::Scoped sl(fxLock);
    effects[t][i].swap(taken);
    effectTypes[t][i] = EffectType::none;
    return taken;
}

Effect* Core::effectAt(int t, int i) const
{
    return t >= 0 && t < maxTracks && i >= 0 && i < maxEffects ? effects[t][i].get() : nullptr;
}

double Core::getPositionBeats() const
{
    return (double) position.load() / samplesPerBeat();
}

double Core::getSmoothPositionBeats() const
{
    if (!playing.load())
        return getPositionBeats();
    std::int64_t p;
    double stamp;
    do { stamp = blockStampMs.load(); p = blockPos.load(); } while (stamp != blockStampMs.load());
    const double elapsedMs = std::clamp(nowMs() - stamp, 0.0, 60.0);
    return ((double) p + elapsedMs * 0.001 * sampleRate.load()) / samplesPerBeat();
}

float Core::arpLevel(int track, int pitch, double secondsAgo) const
{
    if (track < 0 || track >= maxTracks)
        return 0.0f;
    const double elapsedMs = std::clamp(nowMs() - blockStampMs.load(), 0.0, 60.0);
    const auto frame = blockFrames.load() + (std::int64_t) ((elapsedMs * 0.001 - secondsAgo) * sampleRate.load());
    return arpLog[track].level(pitch, frame, (std::int64_t) (arpFadeSeconds * sampleRate.load()));
}

void Core::arpLevels(int track, double secondsAgo, float* out) const
{
    if (track < 0 || track >= maxTracks)
        return;
    const double elapsedMs = std::clamp(nowMs() - blockStampMs.load(), 0.0, 60.0);
    const auto frame = blockFrames.load() + (std::int64_t) ((elapsedMs * 0.001 - secondsAgo) * sampleRate.load());
    arpLog[track].levels(frame, (std::int64_t) (arpFadeSeconds * sampleRate.load()), out);
}

void Core::setPositionBeats(double beats)
{
    position = (std::int64_t) std::llround(beats * samplesPerBeat());
    blockPos = position.load();   // the smooth position must not show the old spot until the next block
    blockStampMs = nowMs();
    jumped = true;
}

void Core::drainRecorded(std::vector<RecEvent>& dest)
{
    int r = fifoRead.load(std::memory_order_acquire);
    const int w = fifoWrite.load(std::memory_order_acquire);
    while (r != w)
    {
        dest.push_back(fifoData[(size_t) r]);
        r = (r + 1) % fifoSize;
    }
    fifoRead.store(r, std::memory_order_release);
}

void Core::pushRecorded(std::int64_t samplePos, const MidiEvent& e)
{
    const int w = fifoWrite.load(std::memory_order_relaxed);
    const int next = (w + 1) % fifoSize;
    if (next == fifoRead.load(std::memory_order_acquire))
        return;   // full: drop
    auto& r = fifoData[(size_t) w];
    r.samplePos = samplePos;
    r.data[0] = e.status; r.data[1] = e.data1; r.data[2] = e.data2;
    fifoWrite.store(next, std::memory_order_release);
}

void Core::prepare(double sr)
{
    sampleRate = sr;
    for (auto& s : synths) s.prepare(sr);
    for (auto& d : drums) d.prepare(sr);
    for (auto& p : pianos) p.prepare(sr);
    for (auto& tn : tones) tn.prepare(sr);
    {
        SpinLock::Scoped sl(fxLock);
        for (auto& chain : effects)
            for (auto& e : chain)
                if (e != nullptr)
                    e->prepare(sr);
    }
    for (auto& s : scratch) s.assign(4096, 0.0f);
    for (auto& s : laneScratch) s.assign(4096, 0.0f);
    eachLaneSet([sr](LaneSet& ls) { ls.synth.prepare(sr); ls.drum.prepare(sr); ls.piano.prepare(sr); ls.tone.prepare(sr); });
    for (auto& v : trackEvents) v.reserve(512);
    eventsOut.reserve(512); songEvents.reserve(4096);
    liveFirst.reserve(512); liveSecond.reserve(512);
}

void Core::killVoices()
{
    for (auto& syn : synths) syn.hardOff();
    for (auto& d : drums) d.hardOff();
    for (auto& p : pianos) p.hardOff();
    for (auto& tn : tones) tn.hardOff();
    eachLaneSet([](LaneSet& ls) { ls.synth.hardOff(); ls.drum.hardOff(); ls.piano.hardOff(); ls.tone.hardOff(); });
}

namespace
{
    void sortByPosition(std::vector<MidiEvent>& v)   // what juce::MidiBuffer did on insertion: by position, stable
    {
        std::stable_sort(v.begin(), v.end(), [](const MidiEvent& a, const MidiEvent& b) { return a.pos < b.pos; });
    }
}

namespace
{
    // Runs the notes of `ev` through the arpeggiator `ar`: all of them while `cfg.on`; otherwise only the notes of clips with ARP
    // (channel 2) while such a clip is playing (`clipArp`); the arpeggiator lets go once it is off again.
    void routeArp(std::vector<MidiEvent>& ev, Arpeggiator& ar, const Arp& cfg, bool clipArp, std::vector<MidiEvent>& tmpIn,
                  std::vector<MidiEvent>& tmpRest, std::vector<MidiEvent>& tmpOut, int n, double clock, double samplesPerBeat, bool reset,
                  ArpLog& log, std::int64_t frame)
    {
        if (!cfg.on && !clipArp && !ar.wasOn)
            return;
        const double stepLen = samplesPerBeat * arpStepBeats(cfg.rate);
        if (cfg.on || !clipArp)
        {
            ar.process(ev, tmpOut, n, cfg, clock, stepLen, reset, &log, frame);
            ev.swap(tmpOut);
            sortByPosition(ev);
            return;
        }
        tmpIn.clear();
        tmpRest.clear();
        for (const auto& e : ev)
            ((e.isNoteOn() || e.isNoteOff()) && (e.status & 0x0F) == 1 ? tmpIn : tmpRest).push_back(e);
        Arp forced = cfg;
        forced.on = true;
        ar.process(tmpIn, tmpOut, n, forced, clock, stepLen, reset, &log, frame);
        ev = tmpRest;
        ev.insert(ev.end(), tmpOut.begin(), tmpOut.end());
        sortByPosition(ev);
    }
}

// Loop playback wraps inside the block: the part up to the loop end is rendered, the position jumps back, the rest follows.
void Core::render(float* const* out, int numChannels, int n, const std::vector<MidiEvent>& live, InstrumentHost* host)
{
    if (!recording.load())
    {
        recordOffset = 0;
        loopPasses = 0;
    }
    if (loopOn.load() && playing.load())
    {
        const double spb = samplesPerBeat();
        const auto loopStart = (std::int64_t) std::llround(loopStartBeat.load() * spb);
        const auto loopEnd = (std::int64_t) std::llround(loopEndBeat.load() * spb);
        std::int64_t pos = position.load();
        if (loopEnd > loopStart && pos == loopEnd)   // exactly at the end (the last block ended there): wrap now
        {
            position = loopStart;
            jumped = true;
            pos = loopStart;
            if (recording.load())
            {
                recordOffset += loopEnd - loopStart;
                ++loopPasses;
            }
        }
        if (loopEnd > loopStart && pos >= loopStart && pos < loopEnd && pos + n > loopEnd)
        {
            const int n1 = (int) (loopEnd - pos);
            liveFirst.clear();
            liveSecond.clear();
            for (const auto& e : live)
            {
                if (e.pos < n1)
                    liveFirst.push_back(e);
                else
                {
                    auto moved = e;
                    moved.pos -= n1;
                    liveSecond.push_back(moved);
                }
            }
            renderBlock(out, numChannels, n1, liveFirst, host);
            position = loopStart;   // back to the start; what sounds there starts again
            jumped = true;
            if (recording.load())
            {
                recordOffset += loopEnd - loopStart;
                ++loopPasses;
            }
            float* shifted[AudioView::maxChannels];
            const int chans = std::min(AudioView::maxChannels, numChannels);
            for (int c = 0; c < chans; ++c)
                shifted[c] = out[c] + n1;
            renderBlock(shifted, numChannels, n - n1, liveSecond, host);
            return;
        }
    }
    renderBlock(out, numChannels, n, live, host);
}

void Core::renderBlock(float* const* out, int numChannels, int n, const std::vector<MidiEvent>& live, InstrumentHost* host)
{
    const int outChannels = std::min(AudioView::maxChannels, numChannels);
    for (int c = 0; c < outChannels; ++c)
        std::fill(out[c], out[c] + n, 0.0f);
    const double sr = sampleRate.load();

    const bool isPlaying = playing.load();
    const bool isRecording = recording.load();
    const bool justStarted = isPlaying && !wasPlaying;
    const bool jumpedNow = jumped.exchange(false);   // the position was moved: notes that sound at the new position must start

    const bool panic = releaseAll.exchange(false);
    const unsigned releaseMask = releaseTracks.exchange(0);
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
        for (auto& syn : synths) syn.allNotesOff();
        for (auto& d : drums) d.allNotesOff();
        for (auto& p : pianos) p.allNotesOff();
        for (auto& tn : tones) tn.allNotesOff();
        eachLaneSet([](LaneSet& ls) { ls.synth.allNotesOff(); ls.drum.allNotesOff(); ls.piano.allNotesOff(); ls.tone.allNotesOff(); });
    }
    else if (releaseMask != 0)
        for (int t = 0; t < maxTracks; ++t)
            if ((releaseMask >> t) & 1u)
            {
                synths[t].allNotesOff();
                drums[t].allNotesOff();
                pianos[t].allNotesOff();
                tones[t].allNotesOff();
                for (auto& a : laneSets[t])
                    if (auto* ls = a.load()) { ls->synth.allNotesOff(); ls->drum.allNotesOff(); ls->piano.allNotesOff(); ls->tone.allNotesOff(); }
            }
    wasPlaying = isPlaying;

    std::shared_ptr<const Song> s;
    {
        SpinLock::Scoped sl(songLock);
        s = song;
    }

    // Live MIDI goes to the armed track; recorded notes go to their own tracks.
    for (auto& b : trackEvents)
        b.clear();
    eachLaneSet([](LaneSet& ls) { ls.events.clear(); });
    const int numTracks = std::min((int) s->tracks.size(), maxTracks);

    // Take lanes with a volume line of their own are played by their own engines (not with an arpeggiator or a hosted plugin).
    unsigned laneMask[maxTracks] = {};
    for (int t = 0; t < numTracks; ++t)
    {
        const auto& tr = s->tracks[(size_t) t];
        const bool anyClipOver = std::any_of(tr.clips.begin(), tr.clips.end(), [](const Clip& c) { return clipOverrides(c); });
        if (tr.laneAuto.empty() && tr.laneSet.empty() && !anyClipOver)
            continue;
        if ((Instrument) instrument[t].load() == Instrument::vst)
        {
            // A hosted plugin is one instrument for the whole track: only the notes of lanes / clips with an arpeggiator
            // of their own take a way of their own, and join the track's notes again before the plugin.
            for (int l = 0; l < maxLaneSets; ++l)
                if (slotHasEngines(tr, l) && laneSets[t][l].load() != nullptr && slotCfg(tr, l).ownArp)
                    laneMask[t] |= 1u << l;
            continue;
        }
        const bool trackArp = tr.arp.on || arp[t].wasOn;   // (the track's arpeggiator would not reach a lane's own engines)
        for (int l = 0; l < maxLaneSets; ++l)
            if (slotHasEngines(tr, l) && laneSets[t][l].load() != nullptr && (!trackArp || slotCfg(tr, l).ownArp))
                laneMask[t] |= 1u << l;
    }
    // A lane moved to engines of its own or back (e.g. its fader left 100 %): notes sounding in the old engine would never
    // get their note-off, so that engine is released and the notes are started again where they belong now.
    unsigned addedMask[maxTracks] = {};
    bool moved[maxTracks] = {};
    for (int t = 0; t < maxTracks; ++t)
    {
        const unsigned removed = prevLaneMask[t] & ~laneMask[t];
        addedMask[t] = laneMask[t] & ~prevLaneMask[t];
        moved[t] = isPlaying && prevLaneMask[t] != laneMask[t];
        prevLaneMask[t] = laneMask[t];
        if (!moved[t])
            continue;
        synths[t].allNotesOff(); drums[t].allNotesOff(); pianos[t].allNotesOff(); tones[t].allNotesOff();
        for (int l = 0; l < maxLaneSets; ++l)
            if ((removed >> l) & 1u)
                if (auto* ls = laneSets[t][l].load()) { ls->synth.allNotesOff(); ls->drum.allNotesOff(); ls->piano.allNotesOff(); ls->tone.allNotesOff(); }
    }
    if (armedTrack.load() >= 0)
        for (const auto& e : live)
            if (e.pos >= 0 && e.pos < n)
                trackEvents[std::min(armedTrack.load(), maxTracks - 1)].push_back(e);

    ClickTriggers clicks;

    if (isPlaying)
    {
        const double spb = 60.0 / s->bpm * sr;
        const std::int64_t pos = position.load();
        const double b0 = (double) pos / spb;
        const double b1 = (double) (pos + n) / spb;
        if (isRecording)
            for (const auto& e : live)
                if ((e.status & 0xF0) == 0x90 || (e.status & 0xF0) == 0x80)
                    pushRecorded(pos + e.pos + recordOffset, e);

        std::shared_ptr<const std::vector<std::pair<int, int>>> solo;
        {
            SpinLock::Scoped sl(soloLock);
            solo = soloSet;
        }
        unsigned laneMasks[maxTracks];
        bool laneAny = false;
        for (int t = 0; t < maxTracks; ++t) { laneMasks[t] = soloLaneBits[t].load(); laneAny = laneAny || laneMasks[t] != 0; }
        const PlaybackFilter filter { solo.get(), soloTrackIdx.load(), isRecording, soloMaskBits.load(), laneMasks, laneAny };   // highlighted clips / track play alone

        // Song playback: note-offs first so that back-to-back notes retrigger cleanly.
        const bool silentTake = songSilent.load() && isRecording;
        for (int t = 0; t < numTracks && !silentTake; ++t)
        {
            songEvents.clear();
            scheduleTrack(*s, t, filter, b0, b1, spb, n, justStarted || jumpedNow || moved[t], songEvents, ~laneMask[t], true);
            trackEvents[t].insert(trackEvents[t].end(), songEvents.begin(), songEvents.end());
            for (int l = 0; l < maxLaneSets; ++l)
                if ((laneMask[t] >> l) & 1u)
                {
                    auto& le = laneSets[t][l].load()->events;
                    const bool hosted = (Instrument) instrument[t].load() == Instrument::vst;   // (all its notes are let go of when one moves)
                    scheduleTrack(*s, t, filter, b0, b1, spb, n, justStarted || jumpedNow || (moved[t] && (hosted || ((addedMask[t] >> l) & 1u) != 0)), le, 1u << l, hosted);
                    sortByPosition(le);
                }
        }

        if (computeClicks(b0, b1, spb, n, countInEnd.load(), metronome.load(), clickStep.load(), clicks, s->barBeats()))
            countInEnd = -1.0e9;   // count-in is over
    }
    for (auto& v : trackEvents)
        sortByPosition(v);

    // Arpeggiators: turn the notes that arrive for a track into a stepped pattern before the instrument sees them.
    {
        const double spbArp = 60.0 / s->bpm * sr;
        const double clock = isPlaying ? (double) position.load() : freeClock;
        for (int t = 0; t < numTracks; ++t)
        {
            const auto& cfg = s->tracks[(size_t) t].arp;
            const double a0 = (double) position.load() / spbArp, a1 = ((double) position.load() + n) / spbArp;
            const bool clipArp = isPlaying && arpClipActive(s->tracks[(size_t) t], a0, a1, ~laneMask[t]);   // clips with ARP are playing
            routeArp(trackEvents[t], arp[t], cfg, clipArp, arpIn, arpRest, eventsOut, n, clock, spbArp, silence || vstOff, arpLog[t], frames);   // a stop also lets go of the arpeggiator's held notes
        }
        if (!isPlaying)
            freeClock += n;
    }

    // Every track renders into a scratch buffer, then is mixed in with its level.
    // All engines run (not only the used ones) so that tails of removed tracks die out.
    for (auto& v : scratch)
        if ((int) v.size() < n)
            v.assign((size_t) n, 0.0f);

    // Effects are skipped for this block in the rare case that the message thread is swapping one in.
    const SpinLock::ScopedTry fxGuard(fxLock);

    for (int t = 0; t < maxTracks; ++t)
    {
        AudioView engView;
        engView.numChannels = outChannels;
        engView.numSamples = n;
        for (int c = 0; c < outChannels; ++c)
        {
            engView.channel[c] = scratch[c].data();
            std::fill(engView.channel[c], engView.channel[c] + n, 0.0f);
        }

        // All engines run so that tails of a replaced instrument die out; only the chosen one gets the notes.
        const auto chosen = (Instrument) instrument[t].load();
        const auto& ev = trackEvents[t];
        synths[t].render(engView, chosen == Instrument::synth ? ev : noEvents, 0, n);
        drums[t].render(engView, chosen == Instrument::drums ? ev : noEvents, 0, n);
        pianos[t].render(engView, chosen == Instrument::piano ? ev : noEvents, 0, n);
        if (isToneInstrument(chosen))
            tones[t].setKind(chosen);
        tones[t].render(engView, isToneInstrument(chosen) ? ev : noEvents, 0, n);

        for (int c = 0; c < outChannels; ++c)
        {
            if ((int) postFx[c].size() < n) postFx[c].assign((size_t) n, 0.0f);
            std::fill(postFx[c].begin(), postFx[c].begin() + n, 0.0f);
        }
        // Take lanes with their own volume line / settings: own engines, own gain, then summed into the track (before the effects).
        for (int l = 0; l < maxLaneSets; ++l)
        {
            auto* ls = laneSets[t][l].load();
            if (ls == nullptr)
                continue;
            const bool wanted = t < numTracks && ((laneMask[t] >> l) & 1u) != 0;
            ls->idle = wanted ? 0 : ls->idle + n;
            if (!wanted && ls->idle > (std::int64_t) (6.0 * sr))
                continue;   // nothing left that could still ring
            auto& src = synths[t].params;
            auto& dst = ls->synth.params;
            const SlotCfg cfg = t < numTracks ? slotCfg(s->tracks[(size_t) t], l) : SlotCfg();
            dst.cutoff = src.cutoff.load(); dst.resonance = src.resonance.load(); dst.volume = src.volume.load(); dst.pan = src.pan.load();
            dst.mute = src.mute.load(); dst.envCustom = src.envCustom.load();
            dst.envA = src.envA.load(); dst.envD = src.envD.load(); dst.envS = src.envS.load(); dst.envR = src.envR.load();
            dst.detune = src.detune.load(); dst.spread = src.spread.load(); dst.glide = src.glide.load();
            dst.lfoDelay = src.lfoDelay.load(); dst.lfoFreq = src.lfoFreq.load(); dst.lfoAmt = src.lfoAmt.load();
            dst.osc2Level = src.osc2Level.load(); dst.osc2Pitch = src.osc2Pitch.load(); dst.osc2Detune = src.osc2Detune.load();
            for (int k = 0; k < numSoundExtras; ++k)
                dst.extra[k] = src.extra[k].load();
            if (cfg.ownSound)
            {
                dst.cutoff = cfg.cutoff; dst.resonance = cfg.resonance;
                dst.envCustom = cfg.env.custom;
                dst.envA = cfg.env.attack; dst.envD = cfg.env.decay; dst.envS = cfg.env.sustain; dst.envR = cfg.env.release;
            }

            AudioView lv;
            lv.numChannels = outChannels;
            lv.numSamples = n;
            for (int c = 0; c < outChannels; ++c)
            {
                if ((int) laneScratch[c].size() < n) laneScratch[c].assign((size_t) n, 0.0f);
                lv.channel[c] = laneScratch[c].data();
                std::fill(lv.channel[c], lv.channel[c] + n, 0.0f);
            }
            {
                // The lane's own arpeggiator (or the track's settings for clips with ARP).
                Arp lc = cfg.ownArp ? cfg.arp : (t < numTracks ? s->tracks[(size_t) t].arp : Arp());
                lc.on = cfg.ownArp && cfg.arp.on;
                const double sbA = 60.0 / s->bpm * sr, p0 = (double) position.load();
                const bool clipArp = isPlaying && t < numTracks && arpClipActive(s->tracks[(size_t) t], p0 / sbA, (p0 + n) / sbA, 1u << l);
                const bool reset = silence || vstOff || (chosen == Instrument::vst && !wanted);
                routeArp(ls->events, ls->arp, lc, clipArp, arpIn, arpRest, laneArpOut, n, isPlaying ? p0 : freeClock, sbA, reset, arpLog[t], frames);
            }
            if (chosen == Instrument::vst)   // only the notes matter: the plugin makes the sound
            {
                trackEvents[t].insert(trackEvents[t].end(), ls->events.begin(), ls->events.end());
                sortByPosition(trackEvents[t]);
                continue;
            }
            const auto& lev = ls->events;
            ls->synth.render(lv, chosen == Instrument::synth ? lev : noEvents, 0, n);
            ls->drum.render(lv, chosen == Instrument::drums ? lev : noEvents, 0, n);
            ls->piano.render(lv, chosen == Instrument::piano ? lev : noEvents, 0, n);
            if (isToneInstrument(chosen))
                ls->tone.setKind(chosen);
            ls->tone.render(lv, isToneInstrument(chosen) ? lev : noEvents, 0, n);

            float g0 = 1.0f, g1 = 1.0f;
            if (t < numTracks)
            {
                const auto& line = laneAutoOf(s->tracks[(size_t) t], slotLane(s->tracks[(size_t) t], l));
                if (!line.empty())
                {
                    const double sb = 60.0 / s->bpm * sr, a0 = (double) position.load() / sb;
                    g0 = autoVolumeAt(line, a0);
                    g1 = isPlaying ? autoVolumeAt(line, ((double) position.load() + n) / sb) : g0;
                }
            }
            // The lane's own fader.
            const float fader = t < numTracks ? laneSettingsOf(s->tracks[(size_t) t], slotLane(s->tracks[(size_t) t], l)).volume : 1.0f;
            const float fader0 = ls->lastVolume < 0.0f ? fader : ls->lastVolume;
            ls->lastVolume = glide(fader0, fader, n, sr);
            g0 *= fader0;
            g1 *= ls->lastVolume;
            // Own effects: the lane runs through its own chain and joins after the track's effects (the track's do not touch it).
            const bool ownFx = cfg.ownFx && fxGuard.isLocked();
            if (ownFx)
                for (auto& e : ls->fx)
                    if (e != nullptr && !e->bypass.load())
                        e->process(lv, s->bpm);
            for (int c = 0; c < outChannels; ++c)
            {
                const float side = cfg.ownPan ? panSide(c, cfg.pan) : 1.0f;   // lane balance (before the track's pan)
                float gain = g0 * side;
                const float inc = (g1 * side - gain) / (float) n;
                float* dstCh = cfg.ownFx ? postFx[c].data() : engView.channel[c];
                for (int i = 0; i < n; ++i)
                {
                    dstCh[i] += lv.channel[c][i] * gain;
                    gain += inc;
                }
            }
        }

        // Hosted instrument (VST3): the host mixes it into the track.
        if (chosen == Instrument::vst && moved[t])   // notes went to another arpeggiator: none may stay hanging
            trackEvents[t].insert(trackEvents[t].begin(), MidiEvent { 0, 0xB0, 123, 0 });
        if (host != nullptr && fxGuard.isLocked() && chosen == Instrument::vst)
            host->renderInstrument(t, engView, ev, silence || vstOff);

        // Insert effects, in order, before the level and mute.
        if (fxGuard.isLocked())
            for (auto& e : effects[t])
                if (e != nullptr && !e->bypass.load())
                    e->process(engView, s->bpm);
        for (int c = 0; c < outChannels; ++c)   // lanes with their own effects join here
            for (int i = 0; i < n; ++i)
                engView.channel[c][i] += postFx[c][(size_t) i];

        // The track's equalizer, over everything the track sends.
        {
            const SpinLock::ScopedTry eqGuard(eqLock);
            if (eqGuard.isLocked())
                eqNow[t] = eqSet[t];
        }
        float* eqChannels[AudioView::maxChannels];
        for (int c = 0; c < outChannels; ++c)
            eqChannels[c] = engView.channel[c];
        eqFx[t].process(eqNow[t], eqChannels, outChannels, n, sr);

        // Fader, mute and balance glide from where the last block left them; the volume line comes on top.
        const float levelTarget = synths[t].params.mute.load() ? 0.0f : synths[t].params.volume.load();
        const float panTarget = synths[t].params.pan.load();
        const float level0 = fadersKnown[t] ? levelNow[t] : levelTarget, pan0 = fadersKnown[t] ? panNow[t] : panTarget;
        const float level1 = levelNow[t] = glide(level0, levelTarget, n, sr);
        const float pan1 = panNow[t] = glide(pan0, panTarget, n, sr);
        fadersKnown[t] = true;
        const auto g = trackGain(t < numTracks ? &s->tracks[(size_t) t] : nullptr, 1.0f, false,
                                 (double) position.load(), n, isPlaying, sr, s->bpm);
        const float gain0 = g.start * level0, gain1 = g.end * level1;
        {
            float blockPeak = 0.0f;
            for (int c = 0; c < std::min(2, outChannels); ++c)
                for (int i = 0; i < n; ++i)
                    blockPeak = std::max(blockPeak, std::abs(engView.channel[c][i]));
            blockPeak *= g.loudest * std::max(level0, level1);
            float cur = trackPeak[t].load();
            while (blockPeak > cur && !trackPeak[t].compare_exchange_weak(cur, blockPeak)) {}
        }
        for (int c = 0; c < outChannels; ++c)
        {
            float startGain = gain0 * panSide(c, pan0);   // balance: the centre stays at full level
            const float increment = (gain1 * panSide(c, pan1) - startGain) / (float) n;
            const float* src = engView.channel[c];
            float* d = out[c];
            for (int i = 0; i < n; ++i)
            {
                d[i] += startGain * src[i];
                startGain += increment;
            }
        }
    }

    // Master level (the metronome stays outside it) and master meter.
    {
        const float masterTarget = masterVolume.load();
        const float mg0 = masterKnown ? masterNow : masterTarget;
        const float mg1 = masterNow = glide(mg0, masterTarget, n, sr);
        masterKnown = true;
        if (stopFade.active())
        {
            float g0 = 1.0f, g1 = 1.0f;
            const bool over = stopFade.step(n, g0, g1);
            for (int c = 0; c < outChannels; ++c)
            {
                float g = g0;
                const float inc = (g1 - g0) / (float) n;
                for (int i = 0; i < n; ++i) { out[c][i] *= g; g += inc; }
            }
            if (over)
            {
                killVoices();   // silent by now: nothing is left to ring on
                // ... and the echoes / reverb tails of the insert effects must not come back once the fade is over.
                if (fxGuard.isLocked())
                    for (auto& fxList : effects)
                        for (auto& e : fxList)
                            if (e != nullptr)
                                e->clearTail();
                // (the own effects of take lanes and of single clips as well)
                if (fxGuard.isLocked())
                    eachLaneSet([](LaneSet& ls) { for (auto& e : ls.fx) if (e != nullptr) e->clearTail(); });
            }
        }
        float peak = 0.0f;
        for (int c = 0; c < outChannels; ++c)
        {
            float mg = mg0;
            const float masterStep = (mg1 - mg0) / (float) n;
            for (int i = 0; i < n; ++i) { out[c][i] *= mg; mg += masterStep; }
            if (c < 2)
                for (int i = 0; i < n; ++i)
                    peak = std::max(peak, std::abs(out[c][i]));
        }
        float cur = masterPeak.load();
        while (peak > cur && !masterPeak.compare_exchange_weak(cur, peak)) {}
    }

    // Metronome click (Metronome.h): added on top of the master level.
    if (clicks.count > 0 || click.active())
    {
        for (int i = 0; i < n; ++i)
        {
            for (int k = 0; k < clicks.count; ++k)
                if (clicks.pos[k] == i)
                    click.trigger(clicks.accent[k]);

            if (click.active())
            {
                const float v = click.tick(sr);
                for (int c = 0; c < outChannels; ++c)
                    out[c][i] += v;
            }
        }
    }

    blockFrames = frames;
    frames += n;

    if (isPlaying)
    {
        blockPos = position.load();
        blockStampMs = nowMs();
        position += n;
    }
    else
    {
        // Stopped: keep the reference fresh, so the first picture after Play does not start from where the last run ended.
        blockPos = position.load();
        blockStampMs = nowMs();
    }
}
}
