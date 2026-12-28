#include "ProjectFile.h"
#include "EffectInfo.h"

namespace ProjectFile
{
    // A clip's own sound settings ("sound": tone / envelope / pan / ARP; the same keys as a lane's).
    static juce::var soundToVar(const LaneSettings& ls)
    {
        auto* lo = new juce::DynamicObject();
        if (ls.ownSound)
        {
            lo->setProperty("cutoff", (double) ls.cutoff);
            lo->setProperty("resonance", (double) ls.resonance);
            if (ls.env.custom)
            {
                lo->setProperty("a", (double) ls.env.attack);
                lo->setProperty("d", (double) ls.env.decay);
                lo->setProperty("s", (double) ls.env.sustain);
                lo->setProperty("r", (double) ls.env.release);
            }
        }
        if (ls.ownPan)
            lo->setProperty("pan", (double) ls.pan);
        if (ls.ownArp)
        {
            auto* ao = new juce::DynamicObject();
            ao->setProperty("on", ls.arp.on);
            ao->setProperty("pattern", ls.arp.pattern);
            ao->setProperty("rate", ls.arp.rate);
            ao->setProperty("octaves", ls.arp.octaves);
            ao->setProperty("gate", (double) ls.arp.gate);
            lo->setProperty("arp", juce::var(ao));
        }
        if (ls.ownFx)
        {
            juce::Array<juce::var> fxs;
            for (auto& e : ls.effects)
            {
                juce::Array<juce::var> params;
                for (float v : e.p)
                    params.add((double) v);
                auto* eo = new juce::DynamicObject();
                eo->setProperty("type", juce::String(effectInfo(e.type).name).toLowerCase());
                eo->setProperty("bypass", e.bypass);
                eo->setProperty("p", juce::var(params));
                fxs.add(juce::var(eo));
            }
            lo->setProperty("effects", juce::var(fxs));
        }
        return juce::var(lo);
    }

    static void soundFromVar(const juce::var& lv, LaneSettings& ls)
    {
        if (lv.hasProperty("cutoff"))
        {
            ls.ownSound = true;
            ls.cutoff = juce::jlimit(0.0f, 1.0f, (float) (double) lv.getProperty("cutoff", 0.65));
            ls.resonance = juce::jlimit(0.0f, 1.0f, (float) (double) lv.getProperty("resonance", 0.1));
            if (lv.hasProperty("a"))
            {
                ls.env.custom = true;
                ls.env.attack = juce::jlimit(0.001f, 8.0f, (float) (double) lv.getProperty("a", 0.01));
                ls.env.decay = juce::jlimit(0.001f, 8.0f, (float) (double) lv.getProperty("d", 0.2));
                ls.env.sustain = juce::jlimit(0.0f, 1.0f, (float) (double) lv.getProperty("s", 0.7));
                ls.env.release = juce::jlimit(0.001f, 8.0f, (float) (double) lv.getProperty("r", 0.3));
            }
        }
        if (const auto av = lv.getProperty("arp", {}); av.isObject())
        {
            ls.ownArp = true;
            ls.arp.on = (bool) av.getProperty("on", false);
            ls.arp.pattern = juce::jlimit(0, arpNumPatterns - 1, (int) av.getProperty("pattern", 0));
            ls.arp.rate = juce::jlimit(0, arpNumRates - 1, (int) av.getProperty("rate", 2));
            ls.arp.octaves = juce::jlimit(1, 3, (int) av.getProperty("octaves", 1));
            ls.arp.gate = juce::jlimit(0.1f, 1.0f, (float) (double) av.getProperty("gate", 0.6));
        }
        if (lv.hasProperty("pan"))
        {
            ls.ownPan = true;
            ls.pan = juce::jlimit(-1.0f, 1.0f, (float) (double) lv.getProperty("pan", 0.0));
        }
        if (auto* fxs = lv.getProperty("effects", {}).getArray())
        {
            ls.ownFx = true;
            for (auto& ev : *fxs)
            {
                if ((int) ls.effects.size() >= maxEffects)
                    break;
                const auto typeName = ev.getProperty("type", "").toString();
                EffectSlot slot;
                slot.type = EffectType::none;
                for (auto candidate : { EffectType::delay, EffectType::reverb, EffectType::chorus, EffectType::distortion, EffectType::compressor })
                    if (typeName == juce::String(effectInfo(candidate).name).toLowerCase())
                        slot.type = candidate;
                if (slot.type == EffectType::none)
                    continue;
                slot.bypass = (bool) ev.getProperty("bypass", false);
                if (auto* params = ev.getProperty("p", {}).getArray())
                    for (int k = 0; k < 3 && k < params->size(); ++k)
                        slot.p[k] = juce::jlimit(0.0f, 1.0f, (float) (double) (*params)[k]);
                ls.effects.push_back(slot);
            }
        }
    }
    juce::String toJson(const Song& song)
    {
        auto* root = new juce::DynamicObject();
        root->setProperty("version", 2);
        root->setProperty("bpm", song.bpm);
        if (song.timeSigNum != 4 || song.timeSigDen != 4)
            root->setProperty("timeSig", juce::Array<juce::var> { song.timeSigNum, song.timeSigDen });   // omitted for 4/4 so older readers see the same file
        root->setProperty("master", (double) song.masterVolume);
        root->setProperty("keyLock", song.keyLock);   // optional: the project's key (see Song::keyLock)

        juce::Array<juce::var> tracks;
        for (auto& track : song.tracks)
        {
            juce::Array<juce::var> clips;
            for (auto& clip : track.clips)
            {
                juce::Array<juce::var> notes;
                for (auto& n : clip.notes)
                {
                    juce::Array<juce::var> note;
                    note.add(n.start);
                    note.add(n.length);
                    note.add(n.pitch);
                    note.add((double) n.velocity);
                    if (n.muted || n.tone != 0)
                        note.add(n.muted ? 1 : 0);   // optional fifth entry: muted
                    if (n.tone != 0)
                        note.add((juce::int64) n.tone);   // optional sixth: the hit's own drum settings
                    notes.add(juce::var(note));
                }
                auto* c = new juce::DynamicObject();
                c->setProperty("start", clip.start);
                c->setProperty("length", clip.length);
                if (!clip.name.empty())
                    c->setProperty("name", juce::String(clip.name));
                if (clip.patternLength > 0.0)
                    c->setProperty("loop", clip.patternLength);
                if (clip.muted)
                    c->setProperty("muted", true);
                if (clip.arp)
                    c->setProperty("arp", true);
                if (clipOverrides(clip))
                    c->setProperty("sound", soundToVar(clip.over));   // optional: the clip's own tone / envelope / pan / ARP
                if (clip.lane > 0)
                    c->setProperty("lane", clip.lane);   // optional: the take lane (older files and the web port work it out from the overlaps)
                c->setProperty("notes", juce::var(notes));
                clips.add(juce::var(c));
            }
            auto* t = new juce::DynamicObject();
            t->setProperty("name", juce::String(track.name));
            t->setProperty("instrument", juce::String(instrumentLabel(track.instrument)).toLowerCase() == "drum machine" ? juce::String("drums")
                                         : track.instrument == Instrument::vst ? juce::String("vst")
                                         : juce::String(instrumentLabel(track.instrument)).toLowerCase());
            if (track.instrument == Instrument::vst)
            {
                t->setProperty("vstId", juce::String(track.vstId));
                t->setProperty("vstName", juce::String(track.vstName));
                t->setProperty("vstState", juce::String(track.vstState));
            }
            t->setProperty("cutoff", (double) track.cutoff);
            t->setProperty("resonance", (double) track.resonance);
            t->setProperty("volume", (double) track.volume);
            t->setProperty("pan", (double) track.pan);
            t->setProperty("mute", track.mute);
            if (const Eq d; ! track.eq.on || ! track.eq.flat() || ! std::equal(std::begin(d.freq), std::end(d.freq), std::begin(track.eq.freq)))
            {
                auto* eq = new juce::DynamicObject();
                juce::Array<juce::var> freq, gain;
                for (int b = 0; b < Eq::bands; ++b)
                {
                    freq.add((double) track.eq.freq[b]);
                    gain.add((double) track.eq.gain[b]);
                }
                eq->setProperty("on", track.eq.on);
                eq->setProperty("freq", freq);
                eq->setProperty("gain", gain);
                t->setProperty("eq", juce::var(eq));
            }
            if (track.collapsed)
                t->setProperty("collapsed", true);
            if (track.drumOrder.size() == 16)
            {
                juce::Array<juce::var> order;
                for (int p : track.drumOrder) order.add(p);
                t->setProperty("drumOrder", order);
            }
            if (track.minLanes > 1)
                t->setProperty("lanes", track.minLanes);
            if (track.colour >= 0)
                t->setProperty("colour", track.colour);
            if (track.autoSlot >= 0)
                t->setProperty("autoSlot", track.autoSlot);
            {
                const SoundPatch d;
                const auto& sp = track.patch;
                auto* po = new juce::DynamicObject();
                auto put = [po](const char* name, float v, float standard) { if (v != standard) po->setProperty(name, (double) v); };
                put("detune", sp.detune, d.detune);       put("spread", sp.spread, d.spread);       put("glide", sp.glide, d.glide);
                put("lfoDelay", sp.lfoDelay, d.lfoDelay); put("lfoFreq", sp.lfoFreq, d.lfoFreq);    put("lfoAmt", sp.lfoAmt, d.lfoAmt);
                put("osc2Level", sp.osc2Level, d.osc2Level); put("osc2Pitch", sp.osc2Pitch, d.osc2Pitch); put("osc2Detune", sp.osc2Detune, d.osc2Detune);
                if (sp.extraFor == (int) track.instrument)
                    for (int k = 0; k < numSoundExtras; ++k)
                        put(("extra" + juce::String(k)).toRawUTF8(), sp.extra[k], d.extra[k]);
                const juce::var patch(po);
                if (po->getProperties().size() > 0)
                    t->setProperty("patch", patch);
            }
            if (track.env.custom)
            {
                auto* eo = new juce::DynamicObject();
                eo->setProperty("a", (double) track.env.attack);
                eo->setProperty("d", (double) track.env.decay);
                eo->setProperty("s", (double) track.env.sustain);
                eo->setProperty("r", (double) track.env.release);
                t->setProperty("env", juce::var(eo));
            }
            if (!track.envStash.empty())
            {
                juce::Array<juce::var> list;
                for (auto& [id, e] : track.envStash)
                {
                    auto* eo = new juce::DynamicObject();
                    eo->setProperty("instrument", id == (int) Instrument::drums ? juce::String("drums")
                                                   : id == (int) Instrument::vst ? juce::String("vst")
                                                   : juce::String(instrumentLabel((Instrument) id)).toLowerCase());
                    eo->setProperty("a", (double) e.attack);
                    eo->setProperty("d", (double) e.decay);
                    eo->setProperty("s", (double) e.sustain);
                    eo->setProperty("r", (double) e.release);
                    list.add(juce::var(eo));
                }
                t->setProperty("envStash", juce::var(list));
            }
            if (track.arp.on || track.arp.pattern != 0 || track.arp.rate != 2 || track.arp.octaves != 1 || track.arp.gate != 0.6f)
            {
                auto* ao = new juce::DynamicObject();
                ao->setProperty("on", track.arp.on);
                ao->setProperty("pattern", track.arp.pattern);
                ao->setProperty("rate", track.arp.rate);
                ao->setProperty("octaves", track.arp.octaves);
                ao->setProperty("gate", (double) track.arp.gate);
                t->setProperty("arp", juce::var(ao));
            }
            if (!track.volumeAuto.empty())
            {
                juce::Array<juce::var> pts;
                for (auto& p : track.volumeAuto)
                {
                    juce::Array<juce::var> pair;
                    pair.add(p.beat);
                    pair.add((double) p.value);
                    pts.add(juce::var(pair));
                }
                t->setProperty("volumeAuto", juce::var(pts));
            }
            if (!track.laneAuto.empty())
            {
                juce::Array<juce::var> lines;   // optional: one volume line per take lane (index = lane), each a list of [beat, value]
                for (auto& line : track.laneAuto)
                {
                    juce::Array<juce::var> pts;
                    for (auto& p : line)
                        pts.add(juce::var(juce::Array<juce::var> { juce::var(p.beat), juce::var((double) p.value) }));
                    lines.add(juce::var(pts));
                }
                t->setProperty("laneAuto", juce::var(lines));
            }
            if (!track.laneSet.empty())
            {
                juce::Array<juce::var> sets;   // optional: own sound / pan / effects per take lane (index = lane); {} = follows the track
                for (auto& ls : track.laneSet)
                {
                    auto* lo = new juce::DynamicObject();
                    if (ls.muted)
                        lo->setProperty("muted", true);
                    if (ls.volume != 1.0f)
                        lo->setProperty("volume", (double) ls.volume);
                    if (ls.ownSound)
                    {
                        lo->setProperty("cutoff", (double) ls.cutoff);
                        lo->setProperty("resonance", (double) ls.resonance);
                        if (ls.env.custom)
                        {
                            lo->setProperty("a", (double) ls.env.attack);
                            lo->setProperty("d", (double) ls.env.decay);
                            lo->setProperty("s", (double) ls.env.sustain);
                            lo->setProperty("r", (double) ls.env.release);
                        }
                    }
                    if (ls.ownPan)
                        lo->setProperty("pan", (double) ls.pan);
                    if (ls.ownArp)
                    {
                        auto* ao = new juce::DynamicObject();
                        ao->setProperty("on", ls.arp.on);
                        ao->setProperty("pattern", ls.arp.pattern);
                        ao->setProperty("rate", ls.arp.rate);
                        ao->setProperty("octaves", ls.arp.octaves);
                        ao->setProperty("gate", (double) ls.arp.gate);
                        lo->setProperty("arp", juce::var(ao));
                    }
                    if (ls.ownFx)
                    {
                        juce::Array<juce::var> fxs;
                        for (auto& e : ls.effects)
                        {
                            juce::Array<juce::var> params;
                            for (float v : e.p)
                                params.add((double) v);
                            auto* eo = new juce::DynamicObject();
                            eo->setProperty("type", juce::String(effectInfo(e.type).name).toLowerCase());
                            eo->setProperty("bypass", e.bypass);
                            eo->setProperty("p", juce::var(params));
                            fxs.add(juce::var(eo));
                        }
                        lo->setProperty("effects", juce::var(fxs));
                    }
                    sets.add(juce::var(lo));
                }
                t->setProperty("laneSet", juce::var(sets));
            }

            juce::Array<juce::var> effects;
            for (auto& e : track.effects)
            {
                juce::Array<juce::var> params;
                for (float v : e.p)
                    params.add((double) v);
                auto* eo = new juce::DynamicObject();
                eo->setProperty("type", juce::String(effectInfo(e.type).name).toLowerCase());
                if (e.type == EffectType::vst)
                {
                    eo->setProperty("vstId", juce::String(e.vstId));
                    eo->setProperty("vstName", juce::String(e.vstName));
                    eo->setProperty("vstState", juce::String(e.vstState));
                }
                eo->setProperty("bypass", e.bypass);
                eo->setProperty("p", juce::var(params));
                effects.add(juce::var(eo));
            }
            t->setProperty("effects", juce::var(effects));
            t->setProperty("clips", juce::var(clips));
            tracks.add(juce::var(t));
        }
        root->setProperty("tracks", juce::var(tracks));
        if (!song.markers.empty())
        {
            juce::Array<juce::var> markers;
            for (auto& m : song.markers)
            {
                juce::Array<juce::var> pair;
                pair.add(m.beat);
                pair.add(juce::String(m.name));
                markers.add(juce::var(pair));
            }
            root->setProperty("markers", juce::var(markers));
        }
        if (!song.sections.empty())
        {
            juce::Array<juce::var> sections;   // optional: named rectangles [name, start, end, firstTrack, lastTrack]
            for (auto& sc : song.sections)
            {
                juce::Array<juce::var> a;
                a.add(juce::String(sc.name)); a.add(sc.start); a.add(sc.end); a.add(sc.firstTrack); a.add(sc.lastTrack); a.add(sc.collapsed);
                sections.add(juce::var(a));
            }
            root->setProperty("sections", juce::var(sections));
        }
        return juce::JSON::toString(juce::var(root));
    }

    bool fromJson(const juce::String& json, Song& song)
    {
        const auto parsed = juce::JSON::parse(json);
        auto* root = parsed.getDynamicObject();
        if (root == nullptr || !root->hasProperty("tracks"))
            return false;

        Song s;
        const double bpm = root->getProperty("bpm");
        s.bpm = bpm > 0.0 ? juce::jlimit(40.0, 240.0, bpm) : 120.0;
        if (auto* ts = root->getProperty("timeSig").getArray(); ts != nullptr && ts->size() == 2)
        {
            const int num = (int) (*ts)[0], den = (int) (*ts)[1];
            if (num >= 1 && num <= 16 && (den == 2 || den == 4 || den == 8 || den == 16))
            {
                s.timeSigNum = num;
                s.timeSigDen = den;
            }
        }
        s.keyLock = root->hasProperty("keyLock") ? juce::jlimit(-1, 23, (int) root->getProperty("keyLock")) : -1;   // files without a key: off, as before
        if (root->hasProperty("master"))
            s.masterVolume = juce::jlimit(0.0f, 1.0f, (float) (double) root->getProperty("master"));

        // Version 1 stored one filter setting for the whole song.
        auto unit = [](const juce::var& v, float fallback)
        { return v.isVoid() ? fallback : juce::jlimit(0.0f, 1.0f, (float) (double) v); };
        const float legacyCutoff = unit(root->getProperty("cutoff"), 0.65f);
        const float legacyRes = unit(root->getProperty("resonance"), 0.1f);

        s.tracks.clear();
        if (auto* tracks = root->getProperty("tracks").getArray())
            for (auto& tv : *tracks)
            {
                if ((int) s.tracks.size() >= maxTracks)
                    break;

                Track track;
                track.name = tv.getProperty("name", "Track " + juce::String((int) s.tracks.size() + 1)).toString().toStdString();
                const auto instrumentName = tv.getProperty("instrument", "synth").toString();
                track.instrument = Instrument::synth;
                for (int k = 0; k <= (int) lastInstrument; ++k)
                {
                    const auto in = (Instrument) k;
                    const juce::String key = in == Instrument::drums ? juce::String("drums") : in == Instrument::vst ? juce::String("vst") : juce::String(instrumentLabel(in)).toLowerCase();
                    if (instrumentName == key) { track.instrument = in; break; }
                }
                track.vstId = tv.getProperty("vstId", "").toString().toStdString();
                track.vstName = tv.getProperty("vstName", "").toString().toStdString();
                track.vstState = tv.getProperty("vstState", "").toString().toStdString();
                if (track.instrument == Instrument::vst && track.vstId.empty())
                    track.instrument = Instrument::synth;
                track.cutoff = unit(tv.getProperty("cutoff", {}), legacyCutoff);
                track.resonance = unit(tv.getProperty("resonance", {}), legacyRes);
                const auto volume = tv.getProperty("volume", {});
                track.volume = volume.isVoid() ? 0.8f : juce::jlimit(0.0f, maxVolume, (float) (double) volume);
                track.pan = tv.getProperty("pan", {}).isVoid() ? 0.0f : juce::jlimit(-1.0f, 1.0f, (float) (double) tv.getProperty("pan", {}));
                track.mute = (bool) tv.getProperty("mute", false);
                if (const auto eq = tv.getProperty("eq", {}); eq.getDynamicObject() != nullptr)
                {
                    track.eq.on = (bool) eq.getProperty("on", true);
                    const auto freq = eq.getProperty("freq", {}), gain = eq.getProperty("gain", {});
                    for (int b = 0; b < Eq::bands; ++b)
                    {
                        if (b < freq.size())
                            track.eq.freq[b] = juce::jlimit(Eq::lowest, Eq::highest, (float) (double) freq[b]);
                        if (b < gain.size())
                            track.eq.gain[b] = juce::jlimit(-Eq::maxGain, Eq::maxGain, (float) (double) gain[b]);
                    }
                }
                track.collapsed = (bool) tv.getProperty("collapsed", false);
                if (const auto* order = tv.getProperty("drumOrder", {}).getArray(); order != nullptr && order->size() == 16)
                {
                    std::vector<int> o;
                    std::set<int> seen;
                    for (const auto& v : *order) { o.push_back((int) v); seen.insert((int) v); }
                    if (seen.size() == 16 && *seen.begin() == 0 && *seen.rbegin() == 15)
                        track.drumOrder = o;
                }
                track.minLanes = juce::jlimit(1, 16, (int) tv.getProperty("lanes", 1));
                track.colour = juce::jlimit(-1, 15, (int) tv.getProperty("colour", -1));
                track.autoSlot = juce::jlimit(-1, 15, (int) tv.getProperty("autoSlot", -1));
                {
                    const auto av = tv.getProperty("arp", {});
                    if (av.isObject())
                    {
                        track.arp.on = (bool) av.getProperty("on", false);
                        track.arp.pattern = juce::jlimit(0, arpNumPatterns - 1, (int) av.getProperty("pattern", 0));
                        track.arp.rate = juce::jlimit(0, arpNumRates - 1, (int) av.getProperty("rate", 2));
                        track.arp.octaves = juce::jlimit(1, 3, (int) av.getProperty("octaves", 1));
                        track.arp.gate = juce::jlimit(0.1f, 1.0f, (float) (double) av.getProperty("gate", 0.6));
                    }
                }
                {
                    {
                        const auto po = tv.getProperty("patch", {});
                        auto take = [&po](const char* name, float& v) { v = juce::jlimit(0.0f, 1.0f, (float) (double) po.getProperty(name, (double) v)); };
                        auto& sp = track.patch;
                        take("detune", sp.detune); take("spread", sp.spread); take("glide", sp.glide);
                        take("lfoDelay", sp.lfoDelay); take("lfoFreq", sp.lfoFreq); take("lfoAmt", sp.lfoAmt);
                        take("osc2Level", sp.osc2Level); take("osc2Pitch", sp.osc2Pitch); take("osc2Detune", sp.osc2Detune);
                        for (int k = 0; k < numSoundExtras; ++k)
                        {
                            const auto x = po.getProperty(juce::Identifier("extra" + juce::String(k)), {});
                            if (! x.isVoid())
                            {
                                sp.extra[k] = juce::jlimit(0.0f, 1.0f, (float) (double) x);
                                sp.extraFor = (int) track.instrument;
                            }
                        }
                    }
                    const auto ev = tv.getProperty("env", {});
                    if (ev.isObject())
                    {
                        track.env.custom = true;
                        track.env.attack = juce::jlimit(0.001f, 8.0f, (float) (double) ev.getProperty("a", 0.01));
                        track.env.decay = juce::jlimit(0.001f, 8.0f, (float) (double) ev.getProperty("d", 0.2));
                        track.env.sustain = juce::jlimit(0.0f, 1.0f, (float) (double) ev.getProperty("s", 0.7));
                        track.env.release = juce::jlimit(0.001f, 8.0f, (float) (double) ev.getProperty("r", 0.3));
                    }
                }
                if (auto* list = tv.getProperty("envStash", {}).getArray())
                    for (auto& ev : *list)
                    {
                        const auto name = ev.getProperty("instrument", "").toString();
                        for (int k = 0; k <= (int) lastInstrument; ++k)
                        {
                            const auto in = (Instrument) k;
                            const juce::String key = in == Instrument::drums ? juce::String("drums") : in == Instrument::vst ? juce::String("vst") : juce::String(instrumentLabel(in)).toLowerCase();
                            if (name != key) continue;
                            Env e;
                            e.custom = true;
                            e.attack = juce::jlimit(0.001f, 8.0f, (float) (double) ev.getProperty("a", 0.01));
                            e.decay = juce::jlimit(0.001f, 8.0f, (float) (double) ev.getProperty("d", 0.2));
                            e.sustain = juce::jlimit(0.0f, 1.0f, (float) (double) ev.getProperty("s", 0.7));
                            e.release = juce::jlimit(0.001f, 8.0f, (float) (double) ev.getProperty("r", 0.3));
                            track.envStash.emplace_back(k, e);
                            break;
                        }
                    }
                if (auto* pts = tv.getProperty("volumeAuto", {}).getArray())
                    for (auto& pv : *pts)
                        if (auto* pair = pv.getArray(); pair != nullptr && pair->size() >= 2)
                            track.volumeAuto.push_back({ (double) (*pair)[0], juce::jlimit(0.0f, 1.0f, (float) (double) (*pair)[1]) });

                if (auto* lines = tv.getProperty("laneAuto", {}).getArray())
                    for (auto& lv : *lines)
                    {
                        track.laneAuto.emplace_back();
                        if (auto* pts = lv.getArray())
                            for (auto& pv : *pts)
                                if (auto* pair = pv.getArray(); pair != nullptr && pair->size() >= 2)
                                    track.laneAuto.back().push_back({ (double) (*pair)[0], juce::jlimit(0.0f, 1.0f, (float) (double) (*pair)[1]) });
                        if (track.laneAuto.size() >= 16) break;
                    }

                if (auto* sets = tv.getProperty("laneSet", {}).getArray())
                    for (auto& lv : *sets)
                    {
                        LaneSettings ls;
                        ls.muted = (bool) lv.getProperty("muted", false);
                        if (!track.laneSet.empty())   // (lane 1 has no fader of its own: it is the track's row)
                            ls.volume = juce::jlimit(0.0f, maxVolume, (float) (double) lv.getProperty("volume", 1.0));
                        if (lv.hasProperty("cutoff"))
                        {
                            ls.ownSound = true;
                            ls.cutoff = juce::jlimit(0.0f, 1.0f, (float) (double) lv.getProperty("cutoff", 0.65));
                            ls.resonance = juce::jlimit(0.0f, 1.0f, (float) (double) lv.getProperty("resonance", 0.1));
                            if (lv.hasProperty("a"))
                            {
                                ls.env.custom = true;
                                ls.env.attack = juce::jlimit(0.001f, 8.0f, (float) (double) lv.getProperty("a", 0.01));
                                ls.env.decay = juce::jlimit(0.001f, 8.0f, (float) (double) lv.getProperty("d", 0.2));
                                ls.env.sustain = juce::jlimit(0.0f, 1.0f, (float) (double) lv.getProperty("s", 0.7));
                                ls.env.release = juce::jlimit(0.001f, 8.0f, (float) (double) lv.getProperty("r", 0.3));
                            }
                        }
                        if (const auto av = lv.getProperty("arp", {}); av.isObject())
                        {
                            ls.ownArp = true;
                            ls.arp.on = (bool) av.getProperty("on", false);
                            ls.arp.pattern = juce::jlimit(0, arpNumPatterns - 1, (int) av.getProperty("pattern", 0));
                            ls.arp.rate = juce::jlimit(0, arpNumRates - 1, (int) av.getProperty("rate", 2));
                            ls.arp.octaves = juce::jlimit(1, 3, (int) av.getProperty("octaves", 1));
                            ls.arp.gate = juce::jlimit(0.1f, 1.0f, (float) (double) av.getProperty("gate", 0.6));
                        }
                        if (lv.hasProperty("pan"))
                        {
                            ls.ownPan = true;
                            ls.pan = juce::jlimit(-1.0f, 1.0f, (float) (double) lv.getProperty("pan", 0.0));
                        }
                        if (auto* fxs = lv.getProperty("effects", {}).getArray())
                        {
                            ls.ownFx = true;
                            for (auto& ev : *fxs)
                            {
                                if ((int) ls.effects.size() >= maxEffects)
                                    break;
                                const auto typeName = ev.getProperty("type", "").toString();
                                EffectSlot slot;
                                slot.type = EffectType::none;
                                for (auto candidate : { EffectType::delay, EffectType::reverb, EffectType::chorus, EffectType::distortion, EffectType::compressor })
                                    if (typeName == juce::String(effectInfo(candidate).name).toLowerCase())
                                        slot.type = candidate;
                                if (slot.type == EffectType::none)
                                    continue;
                                slot.bypass = (bool) ev.getProperty("bypass", false);
                                if (auto* params = ev.getProperty("p", {}).getArray())
                                    for (int k = 0; k < 3 && k < params->size(); ++k)
                                        slot.p[k] = juce::jlimit(0.0f, 1.0f, (float) (double) (*params)[k]);
                                ls.effects.push_back(slot);
                            }
                        }
                        track.laneSet.push_back(std::move(ls));
                        if (track.laneSet.size() >= 16) break;
                    }

                if (auto* effects = tv.getProperty("effects", {}).getArray())
                    for (auto& ev : *effects)
                    {
                        if ((int) track.effects.size() >= maxEffects)
                            break;
                        const auto typeName = ev.getProperty("type", "").toString();
                        EffectSlot slot;
                        slot.type = EffectType::none;
                        for (auto candidate : { EffectType::delay, EffectType::reverb, EffectType::chorus,
                                                EffectType::distortion, EffectType::compressor, EffectType::vst })
                            if (typeName == juce::String(effectInfo(candidate).name).toLowerCase())
                                slot.type = candidate;
                        if (slot.type == EffectType::none)
                            continue;   // unknown effect: skip it
                        if (slot.type == EffectType::vst)
                        {
                            slot.vstId = ev.getProperty("vstId", "").toString().toStdString();
                            slot.vstName = ev.getProperty("vstName", "").toString().toStdString();
                            slot.vstState = ev.getProperty("vstState", "").toString().toStdString();
                            if (slot.vstId.empty())
                                continue;
                        }
                        slot.bypass = (bool) ev.getProperty("bypass", false);
                        if (auto* params = ev.getProperty("p", {}).getArray())
                            for (int k = 0; k < 3 && k < params->size(); ++k)
                                slot.p[k] = juce::jlimit(0.0f, 1.0f, (float) (double) (*params)[k]);
                        track.effects.push_back(slot);
                    }

                if (auto* clips = tv.getProperty("clips", {}).getArray())
                    for (auto& cv : *clips)
                    {
                        Clip clip;
                        clip.start = juce::jmax(0.0, (double) cv.getProperty("start", 0.0));
                        clip.name = cv.getProperty("name", "").toString().toStdString();
                        clip.length = juce::jmax(1.0, (double) cv.getProperty("length", 4.0));
                        clip.patternLength = juce::jmax(0.0, (double) cv.getProperty("loop", 0.0));
                        clip.lane = juce::jlimit(0, 64, (int) cv.getProperty("lane", 0));
                        clip.muted = (bool) cv.getProperty("muted", false);
                        clip.arp = (bool) cv.getProperty("arp", false);
                        if (const auto sv = cv.getProperty("sound", {}); sv.isObject())
                            soundFromVar(sv, clip.over);
                        if (auto* notes = cv.getProperty("notes", {}).getArray())
                            for (auto& nv : *notes)
                                if (auto* a = nv.getArray(); a != nullptr && a->size() >= 4)
                                {
                                    Note n;
                                    n.start = juce::jmax(0.0, (double) (*a)[0]);
                                    n.length = juce::jmax(0.0625, (double) (*a)[1]);
                                    n.pitch = juce::jlimit(0, 127, (int) (*a)[2]);
                                    n.velocity = juce::jlimit(0.0f, 1.0f, (float) (double) (*a)[3]);
                                    n.muted = a->size() >= 5 && (int) (*a)[4] != 0;
                                    n.tone = a->size() >= 6 ? (std::uint64_t) juce::jmax((juce::int64) 0, (juce::int64) (*a)[5]) : 0;
                                    clip.notes.push_back(n);
                                }
                        track.clips.push_back(std::move(clip));
                    }
                tidyTakes(track);   // lanes are recomputed from the overlaps
                clipArpToOverride(track);
                s.tracks.push_back(std::move(track));
            }
        if (s.tracks.empty())
            s.tracks.resize(1);

        if (auto* markers = root->getProperty("markers").getArray())
            for (auto& mv : *markers)
                if ((int) s.markers.size() < maxMarkers)
                    if (auto* pair = mv.getArray(); pair != nullptr && pair->size() >= 2)
                        s.markers.push_back({ juce::jmax(0.0, (double) (*pair)[0]), (*pair)[1].toString().toStdString() });
        std::stable_sort(s.markers.begin(), s.markers.end(), [](const Marker& a, const Marker& b) { return a.beat < b.beat; });
        if (auto* sections = root->getProperty("sections").getArray())
            for (auto& sv : *sections)
                if ((int) s.sections.size() < maxSections)
                    if (auto* a = sv.getArray(); a != nullptr && a->size() >= 5)
                    {
                        Section sc;
                        sc.name = (*a)[0].toString().toStdString();
                        sc.start = juce::jmax(0.0, (double) (*a)[1]);
                        sc.end = juce::jmax(sc.start + 1.0, (double) (*a)[2]);
                        sc.firstTrack = juce::jlimit(0, (int) s.tracks.size() - 1, (int) (*a)[3]);
                        sc.lastTrack = juce::jlimit(sc.firstTrack, (int) s.tracks.size() - 1, (int) (*a)[4]);
                        sc.collapsed = a->size() >= 6 && (bool) (*a)[5];
                        s.sections.push_back(sc);
                    }

        song = std::move(s);
        return true;
    }
}
