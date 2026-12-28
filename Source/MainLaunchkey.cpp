// Novation Launchkey MK4 in DAW mode: pads as track selectors or step sequencer (lit), knobs for the track's sound,
// transport and track buttons. The messages themselves are in engine/Launchkey.h.
#include "MainComponent.h"
#include "Palette.h"
#include "EffectInfo.h"
#include "../engine/DrumKit.h"
#include "../engine/Launchkey.h"
#include "../engine/SongEdit.h"

namespace
{
    // Windows calls the second (DAW) interface "MIDIIN2 (...)" / "MIDIOUT2 (...)", macOS "... DAW ...".
    bool isDawPort(const juce::String& name)
    {
        return name.containsIgnoreCase("Launchkey") && (name.startsWithIgnoreCase("MIDIIN2") || name.startsWithIgnoreCase("MIDIOUT2")
                                                        || name.containsIgnoreCase("DAW"));
    }
    juce::MidiMessage raw(int status, int d1, int d2) { return juce::MidiMessage(status, d1, d2); }
    const char* const knobNames[Launchkey::knobs] = { "cutoff / tone", "resonance / decay", "attack", "release", "reverb", "delay", "pan", "volume" };
}

struct MainComponent::LaunchkeyDevice : private juce::MidiInputCallback
{
    MainComponent& owner;
    std::unique_ptr<juce::MidiInput> in;
    std::unique_ptr<juce::MidiOutput> out;
    juce::String inId;

    bool shiftDown = false;
    // A highlighted drum track: the pads are its drums, as in the Beat builder.
    bool funcDown = false, funcUsed = false;   // Func held: a pad erases its drum (let go unused, it is the loop button)
    bool drumsShown = false;
    int padPlaying[Launchkey::pads] = {};      // the note each held pad sounds (0: none)
    bool stepsShown = false;
    juce::uint32 layoutSentMs = 0;   // when we last set up the pads (the keyboard may report that back)
    int sound = 0;        // step sequencer: which drum sound, or (other instruments) semitones above middle C
    int page = 0;         // step sequencer: which 16 steps
    int soundFor = -1;    // the track, instrument and clip that sound was last checked against
    int rowUses = 0;      // how often a row had been used in the Steps view when the pads last followed it
    int padShown[Launchkey::pads];
    int padRgbShown[Launchkey::pads];
    int knobShown[Launchkey::knobs];
    juce::String screenShown[Launchkey::knobs];   // the three lines each knob's pop-up on the keyboard's screen holds
    int playShown = -1, recordShown = -1;
    bool beatShown = false;

    explicit LaunchkeyDevice(MainComponent& o) : owner(o) { forget(); }

    ~LaunchkeyDevice() override
    {
        if (in != nullptr)
            in->stop();
        if (out != nullptr)
        {
            out->sendMessageNow(raw(0xb6, 0x54, 0));    // drum pads back to the keyboard itself
            out->sendMessageNow(raw(0x9f, 0x0c, 0));    // leave DAW mode
        }
    }

    bool open(const juce::MidiDeviceInfo& input, const juce::MidiDeviceInfo& output)
    {
        out = juce::MidiOutput::openDevice(output.identifier);
        in = juce::MidiInput::openDevice(input.identifier, this);
        if (in == nullptr || out == nullptr)   // another program has it
        {
            in.reset();
            out.reset();
            return false;
        }
        inId = input.identifier;
        in->start();
        enterDawMode();
        return true;
    }

    // Also called again later: another program that closes (the web app, for one) takes the keyboard out of DAW mode.
    void enterDawMode()
    {
        out->sendMessageNow(raw(0x9f, 0x0c, 0x7f));   // DAW mode
        out->sendMessageNow(raw(0xb6, 0x54, 1));      // picking the drum layout on the keyboard is reported to us
        // The pop-up of every knob: three lines, shown by the keyboard itself when the knob is turned.
        for (int k = 0; k < Launchkey::knobs; ++k)
        {
            const juce::uint8 config[] = { 0x00, 0x20, 0x29, 0x02, 0x13, 0x04, (juce::uint8) (Launchkey::firstKnobCc + k), 0x62 };
            out->sendMessageNow(juce::MidiMessage::createSysExMessage(config, (int) sizeof(config)));
        }
        stepsShown = owner.stepsOpen;
        sendLayout();
    }

    void forget()
    {
        std::fill(std::begin(padShown), std::end(padShown), -1);
        std::fill(std::begin(padRgbShown), std::end(padRgbShown), -1);
        std::fill(std::begin(knobShown), std::end(knobShown), -1);
        std::fill(std::begin(screenShown), std::end(screenShown), juce::String());
        playShown = recordShown = -1;
    }

    void sendLayout()
    {
        // Always the DAW layout: in the drum layout the keyboard lights a pressed pad green by itself.
        out->sendMessageNow(raw(0xb6, 0x1d, Launchkey::dawLayout));
        layoutSentMs = juce::Time::getMillisecondCounter();
        forget();
    }

    // MIDI thread. Everything is handled on the message thread.
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) override
    {
        if (m.getRawDataSize() != 3)
            return;
        const auto* d = m.getRawData();
        const auto e = Launchkey::parse(d[0], d[1], d[2]);
        if (e.kind == Launchkey::Kind::none)
            return;
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(&owner), e]
        {
            if (safe != nullptr && safe->launchkey != nullptr)
                safe->launchkey->handle(e);
        });
    }

    void handle(const Launchkey::Event& e)
    {
        // While a song is exported the export drives the engine: only Shift is still followed.
        if (owner.exporting && !(e.kind == Launchkey::Kind::button && e.index == Launchkey::shift))
            return;
        if (owner.beatOpen.load())
            return handleBeat(e);
        switch (e.kind)
        {
            case Launchkey::Kind::drumPad:
            case Launchkey::Kind::drumPadUp: break;
            case Launchkey::Kind::stepPad:
                if (owner.stepsOpen)                 toggleStep(e.index);
                else if (drumMode() && ! shiftDown)  drumPad(e.index, e.value);
                else                                 selectTrack(firstPadTrack() + e.index);
                break;
            case Launchkey::Kind::stepPadUp: releasePad(e.index); break;
            case Launchkey::Kind::knob:      turn(e.index, (float) e.value / 127.0f);
                // Not sent back to the knob being turned: pan's dead centre would pull it back again and again.
                knobShown[e.index] = knobPosition(e.index);
                break;
            case Launchkey::Kind::button:    press(e.index, e.value > 0); break;
            case Launchkey::Kind::padLayout:
                // "Drum" picked on the keyboard switches between the step sequencer and the track pads.
                if (e.index == Launchkey::drumLayout && juce::Time::getMillisecondCounter() - layoutSentMs > 500)
                {
                    if (owner.stepsOpen) owner.closeSteps();
                    else                 owner.openSteps();
                    stepsShown = owner.stepsOpen;
                    page = 0;
                    sendLayout();
                }
                break;
            case Launchkey::Kind::none: break;
        }
        update();
    }

    bool drumMode() const { return ! owner.stepsOpen && owner.trackActive && isDrumTrack(); }

    void drumPad(int pad, int velocity)
    {
        const int drum = BeatBuilderPanel::padDrum(pad);
        if (funcDown)
        {
            funcUsed = true;
            return eraseDrum(drum);
        }
        releasePad(pad);
        padPlaying[pad] = drumFirstNote + drum;
        owner.handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOn(1, padPlaying[pad], (juce::uint8) juce::jlimit(1, 127, velocity)));
    }

    void releasePad(int pad)
    {
        if (padPlaying[pad] > 0)
            owner.handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOff(1, padPlaying[pad]));
        padPlaying[pad] = 0;
    }

    // The clip of the drum track the pads go by: the one playing; stopped, the highlighted one, else the one at the position line.
    int drumClip() const
    {
        const int t = owner.armedTrack;
        const double at = owner.sequencer.getPositionBeats();
        if (! owner.sequencer.isPlaying() && owner.timeline.selectedClipTrack == t && SongEdit::validClip(owner.song, t, owner.timeline.selectedClip))
            return owner.timeline.selectedClip;
        const auto& clips = owner.song.tracks[(size_t) t].clips;
        for (int i = (int) clips.size(); --i >= 0;)
            if (at >= clips[(size_t) i].start && at < clips[(size_t) i].start + clips[(size_t) i].length)
                return i;
        return -1;
    }

    void eraseDrum(int drum)
    {
        if (owner.tracksLocked())
            return say("nothing can be erased while recording");
        const int t = owner.armedTrack, i = drumClip();
        if (i < 0)
            return say("no clip to erase from");
        auto& notes = owner.song.tracks[(size_t) t].clips[(size_t) i].notes;
        const auto before = notes.size();
        notes.erase(std::remove_if(notes.begin(), notes.end(), [drum](const Note& n) { return drumIndex(n.pitch) == drum; }), notes.end());
        if (notes.size() == before)
            return;
        owner.refreshRollIfShowing(t, i);
        owner.publishSong();
        owner.timeline.repaint();
        say(drumLibrary().name(drum) + " erased");
    }

    // As in the Beat builder: white when the drum sounds, the track's colour when the clip has it (red while Func is
    // held: these can be erased), else a faint glow.
    int drumColour(int pad) const
    {
        const int t = owner.armedTrack, drum = BeatBuilderPanel::padDrum(pad), shown = drumClip();
        const auto& clips = owner.song.tracks[(size_t) t].clips;
        const double now = owner.sequencer.getPositionBeats();
        bool used = false, sounding = owner.sequencer.isNoteHeld(drumFirstNote + drum);
        for (int i = 0; i < (int) clips.size(); ++i)
        {
            const auto& c = clips[(size_t) i];
            if (shown >= 0 && i != shown)
                continue;
            forEachClipNote(c, [&](double start, double, const Note& n)
            {
                if (drumIndex(n.pitch) != drum)
                    return;
                used = true;
                if (owner.sequencer.isPlaying() && ! c.muted && ! n.muted && now >= start && now < start + 0.2)
                    sounding = true;
            });
        }
        return sounding ? Launchkey::white : used ? (funcDown ? Launchkey::red : trackTint(t)) : Launchkey::faint;
    }

    // While the Beat builder is open the pads are its drums, knobs 1-3 its swing, feel and strength.
    void handleBeat(const Launchkey::Event& e)
    {
        auto& panel = owner.beatPanel;
        switch (e.kind)
        {
            case Launchkey::Kind::stepPad:
            case Launchkey::Kind::drumPad:
                panel.pad(e.index, (float) e.value / 127.0f);
                panel.refresh();
                break;
            case Launchkey::Kind::knob:
                if (e.index < 3)
                {
                    panel.setFeel(e.index, (float) e.value / 127.0f);
                    knobShown[e.index] = e.value;
                }
                break;
            case Launchkey::Kind::button:
                if (e.index == Launchkey::shift)
                    shiftDown = e.value > 0;
                else if (e.index == Launchkey::func)
                    panel.eraseHeld = e.value > 0;
                else if (e.value > 0 && e.index == Launchkey::play)
                    panel.togglePlay();
                else if (e.value > 0 && e.index == Launchkey::record && shiftDown)
                    panel.undoStep();
                break;
            case Launchkey::Kind::padLayout:   // the pads stay ours to light
                if (e.index == Launchkey::drumLayout && juce::Time::getMillisecondCounter() - layoutSentMs > 500)
                    sendLayout();
                break;
            default: break;
        }
        update();
    }

    // The pads in the Beat builder: white when the drum sounds, its colour with hits in the loop (red while Func is
    // held: these can be erased), else a faint glow.
    void updateBeat()
    {
        const auto& panel = owner.beatPanel;
        const int tint = Launchkey::paletteColour(beatBlue.getARGB() & 0xffffff);   // the Beat builder is blue
        for (int i = 0; i < Launchkey::pads; ++i)
        {
            const int drum = BeatBuilderPanel::padDrum(i);
            const bool used = owner.beatMaker.hasDrum(drum);
            const int colour = panel.isSounding(drum) ? Launchkey::white : drum == panel.editedDrum() ? tint : used ? (panel.eraseHeld ? Launchkey::red : tint) : Launchkey::faint;
            const bool pulse = drum == panel.editedDrum() && ! panel.isSounding(drum);   // the edited drum pulses
            if (const int look = colour + (pulse ? 256 : 0); look != padShown[i])
            {
                padShown[i] = look;
                padRgbShown[i] = -1;
                out->sendMessageNow(raw(pulse ? 0x92 : 0x90, Launchkey::stepPadNote(i), colour));
            }
        }
        static const char* const names[3] = { "swing", "feel", "strength" };
        for (int k = 0; k < 3; ++k)
        {
            const int v = juce::jlimit(0, 127, juce::roundToInt(panel.feel(k) * 127.0f));
            if (v != knobShown[k])
                out->sendMessageNow(raw(0xbf, Launchkey::firstKnobCc + k, knobShown[k] = v));
            const int percent = juce::roundToInt(k == 2 ? owner.beatMaker.strength * 100.0f : panel.feel(k) * 100.0f);
            const juce::String value = juce::String(percent) + " %", all = "beat\n" + juce::String(names[k]) + "\n" + value;
            if (all != screenShown[k])
            {
                screenShown[k] = all;
                sendScreenText(k, 0, "Beat builder");
                sendScreenText(k, 1, names[k]);
                sendScreenText(k, 2, value);
            }
        }
        const int playing = owner.beatMaker.isRunning() ? 21 : 0;
        if (playing != playShown)
            out->sendMessageNow(raw(0xb0, Launchkey::play, playShown = playing));
    }

    void say(const juce::String& text)
    {
        owner.statusMessage = "Launchkey: " + text;
        owner.statusMessageUntilMs = juce::Time::getMillisecondCounter() + 3000;
        owner.repaint();
    }

    bool isDrumTrack() const
    {
        const int t = owner.armedTrack;
        return t >= 0 && t < (int) owner.song.tracks.size() && owner.song.tracks[(size_t) t].instrument == Instrument::drums;
    }
    int stepPitch() const { return isDrumTrack() ? drumFirstNote + (((sound % drumPads) + drumPads) % drumPads) : juce::jlimit(0, 127, 60 + sound); }

    // With the Steps view closed every pad stands for a track (16 at a time: the block with the selected one).
    int firstPadTrack() const { return juce::jmax(0, owner.armedTrack) / Launchkey::pads * Launchkey::pads; }

    // A press on a track pad: mutes / unmutes while the song plays; else selects the track, or deselects the selected one.
    // A dark pad adds a track.
    void selectTrack(int t)
    {
        if (t < 0)
            return;
        if (t >= (int) owner.song.tracks.size())
        {
            const auto before = owner.song.tracks.size();
            owner.addTrack();
            if (owner.song.tracks.size() > before)
            {
                owner.trackActive = true;
                owner.syncEngines();
            }
        }
        else if (owner.sequencer.isPlaying())
        {
            if (owner.timeline.onSetMute)
                owner.timeline.onSetMute(t, !owner.song.tracks[(size_t) t].mute);
        }
        else if (owner.trackActive && t == owner.armedTrack)
        {
            if (owner.timeline.onToggleTrack)
                owner.timeline.onToggleTrack(t);   // no track is highlighted any more
        }
        else if (t != owner.armedTrack)
            owner.setArmedTrack(t);
        else
        {
            owner.trackActive = true;
            owner.syncEngines();
        }
        owner.timeline.repaint();
        page = 0;
        forget();
    }

    void changeTrack(int by)
    {
        const int n = (int) owner.song.tracks.size();
        if (n > 0)
            owner.setArmedTrack(juce::jlimit(0, n - 1, owner.armedTrack + by));
        page = 0;
        forget();
    }

    void changeSound(int by)
    {
        sound = isDrumTrack() ? (sound + by + drumPads) % drumPads : juce::jlimit(-48, 48, sound + by);
        const int pitch = stepPitch();
        say("steps of " + (isDrumTrack() ? drumLibrary().name(drumIndex(pitch)) : juce::MidiMessage::getMidiNoteName(pitch, true, true, 4)));
    }

    // The end of the last clip of the song.
    double songEnd() const
    {
        double end = 0.0;
        for (const auto& tr : owner.song.tracks)
            for (const auto& c : tr.clips)
                end = juce::jmax(end, c.start + c.length);
        return end;
    }
    void jumpTo(double beat)
    {
        owner.seek(beat);   // (not while recording)
        owner.timeline.scrollToPlayhead();
    }

    void press(int button, bool down)
    {
        using namespace Launchkey;
        if (button == shift)
        {
            shiftDown = down;
            return;
        }
        if (button == func && (funcDown || (down && drumMode())))
        {
            if (down)
                funcUsed = false;
            funcDown = down;
            if (down || funcUsed)
                return;
            down = true;   // let go without a pad: what the button does otherwise
        }
        if (!down)
            return;
        switch (button)
        {
            case play:
                if (shiftDown) { if (owner.sequencer.isPlaying()) owner.togglePlay(); owner.seek(0.0); owner.timeline.scrollToPlayhead(); }
                else owner.togglePlay();
                break;
            case record: if (shiftDown) owner.undo(); else owner.toggleRecord(); break;
            case func:
                if (shiftDown) owner.sequencer.setMetronome(!owner.sequencer.isMetronomeOn());
                else owner.toggleLoop();
                break;
            // Up / down jump to the very start / end; with Shift they step through the sounds (Steps view) or the tracks.
            case padUp:
                if (!shiftDown) jumpTo(0.0);
                else if (owner.stepsOpen) changeSound(1);
                else changeTrack(-1);
                break;
            case padDown:
                if (!shiftDown) jumpTo(songEnd());
                else if (owner.stepsOpen) changeSound(-1);
                else changeTrack(1);
                break;
            case trackLeft:  changeTrack(-1); break;
            case trackRight: changeTrack(1);  break;
            case pageRight:
                if (owner.stepsOpen)
                {
                    page = (page + 1) % juce::jmax(1, (steps() + Launchkey::pads - 1) / Launchkey::pads);
                    say("steps " + juce::String(page * Launchkey::pads + 1) + " to " + juce::String((page + 1) * Launchkey::pads));
                }
                break;
            default: break;
        }
    }

    // The clip the step sequencer shows (null = none).
    Clip* stepClip()
    {
        const int t = owner.stepSeq.getTrack(), i = owner.stepSeq.getClip();
        if (!owner.stepsOpen || t != owner.armedTrack || !SongEdit::validClip(owner.song, t, i))
            return nullptr;
        return &owner.song.tracks[(size_t) t].clips[(size_t) i];
    }
    static double contentBeats(const Clip& c) { return c.patternLength > 0.0 ? c.patternLength : c.length; }
    int steps()
    {
        const auto* c = stepClip();
        return c == nullptr ? Launchkey::pads : juce::jmax(1, (int) std::ceil(contentBeats(*c) / owner.stepSeq.gridBeats() - 1.0e-9));
    }
    // The note of the chosen sound that starts in this step, else a longer one reaching into it (-1 = none).
    int noteAt(const Clip& c, int step) const
    {
        const double unit = owner.stepSeq.gridBeats(), lo = step * unit - unit / 2, hi = step * unit + unit / 2;
        const int pitch = stepPitch();
        const bool drums = isDrumTrack();
        const auto same = [pitch, drums](const Note& n) { return drums ? drumIndex(n.pitch) == drumIndex(pitch) : n.pitch == pitch; };
        for (int k = 0; k < (int) c.notes.size(); ++k)
            if (const auto& n = c.notes[(size_t) k]; same(n) && n.start >= lo && n.start < hi)
                return k;
        for (int k = 0; k < (int) c.notes.size(); ++k)
            if (const auto& n = c.notes[(size_t) k]; same(n) && n.start < lo && n.start + n.length > step * unit + 1.0e-6)
                return k;
        return -1;
    }

    void toggleStep(int pad)
    {
        if (!owner.stepsOpen || owner.tracksLocked())
            return;
        owner.syncStepSequencer();   // right after a track change it may still show the old track
        bool madeClip = false;
        if (stepClip() == nullptr)   // nothing to write into yet: make a one-bar clip
        {
            if (owner.stepSeq.onCreateClip == nullptr)
                return;
            const int i = owner.stepSeq.onCreateClip(owner.armedTrack);
            if (i < 0)
                return;
            owner.stepSeq.setClip(owner.armedTrack, i);
            page = 0;
            madeClip = true;
        }
        auto* c = stepClip();
        const int step = page * Launchkey::pads + pad;
        if (c == nullptr || step >= steps())
        {
            if (madeClip && owner.stepSeq.onChanged)
                owner.stepSeq.onChanged();   // the new clip still has to be published (and undoable)
            return;
        }
        if (const int k = noteAt(*c, step); k >= 0)
            c->notes.erase(c->notes.begin() + k);
        else
        {
            Note n;
            n.start = step * owner.stepSeq.gridBeats();
            n.length = juce::jmin(owner.stepSeq.newStepLength(), contentBeats(*c) - n.start);
            n.pitch = stepPitch();
            for (const auto& o : c->notes)   // does not run into the next note of the same pitch
                if (o.pitch == n.pitch && o.start > n.start + 1.0e-6)
                    n.length = juce::jmin(n.length, o.start - n.start);
            n.velocity = 0.787f;
            c->notes.push_back(n);
        }
        if (owner.stepSeq.onChanged)
            owner.stepSeq.onChanged();
        const auto scroll = owner.stepSeq.getScrollStep();
        const int row = owner.stepSeq.getScrollRow();
        owner.stepSeq.reload();
        owner.stepSeq.setScroll(scroll, row);
    }

    // Knobs: cutoff, resonance, attack, release, reverb, delay, pan, volume of the selected track.
    void turn(int knob, float v)
    {
        const int t = owner.armedTrack;
        if (t < 0 || t >= (int) owner.song.tracks.size())
            return;
        auto& tr = owner.song.tracks[(size_t) t];
        switch (knob)
        {
            case 0: owner.applyContinuous(MidiLearn::cutoff, v);    break;
            case 1: owner.applyContinuous(MidiLearn::resonance, v); break;
            case 6: owner.applyContinuous(MidiLearn::pan, v);       break;
            case 7: owner.applyContinuous(MidiLearn::volume, v);    break;
            case 2:
            case 3:
            {
                if (!instrumentHasEnvelope(tr.instrument))
                    return say("this instrument has no attack or release");
                if (!tr.env.custom)
                {
                    tr.env = instrumentDefaultEnv(tr.instrument, tr.resonance);
                    tr.env.custom = true;
                }
                if (knob == 2) tr.env.attack = 0.001f + 5.0f * v * v;
                else           tr.env.release = 0.005f + 8.0f * v * v;
                applySound(t, knob);
                break;
            }
            default:
            {
                const auto type = knob == 4 ? EffectType::reverb : EffectType::delay;
                auto it = std::find_if(tr.effects.begin(), tr.effects.end(), [type](const EffectSlot& s) { return s.type == type; });
                if (it == tr.effects.end())
                {
                    if (v <= 0.0f || (int) tr.effects.size() >= maxEffects)
                        return;
                    EffectSlot slot;
                    slot.type = type;
                    std::copy_n(effectInfo(type).defaults, 3, slot.p);
                    it = tr.effects.insert(tr.effects.end(), slot);
                }
                it->p[2] = v;   // the mix
                it->bypass = false;
                applySound(t, knob);
                break;
            }
        }
        say(juce::String(knobNames[knob]) + "  "   // the volume knob reads in decibels, the others in percent
              + (knob == 7 ? dbText(faderToGain(v)) : juce::String(juce::roundToInt(v * 100.0f)) + " %"));
    }

    // Makes a turned knob heard, as one undo step per turn (the notes that sound carry on).
    void applySound(int track, int knob)
    {
        owner.syncEngines();
        owner.publishSong("launchkey" + juce::String(track * 10 + knob), true);
    }

    // Where the knobs stand for the selected track, so turning one does not jump (-1 = leave it).
    int knobPosition(int knob) const
    {
        const int t = owner.armedTrack;
        if (t < 0 || t >= (int) owner.song.tracks.size())
            return -1;
        const auto& tr = owner.song.tracks[(size_t) t];
        const auto env = tr.env.custom ? tr.env : instrumentDefaultEnv(tr.instrument, tr.resonance);
        const auto mix = [&tr](EffectType type)
        {
            for (const auto& s : tr.effects)
                if (s.type == type && !s.bypass)
                    return s.p[2];
            return 0.0f;
        };
        float v = 0.0f;
        switch (knob)
        {
            case 0: v = tr.cutoff; break;
            case 1: v = tr.resonance; break;
            case 2: v = std::sqrt(juce::jmax(0.0f, env.attack - 0.001f) / 5.0f); break;
            case 3: v = std::sqrt(juce::jmax(0.0f, env.release - 0.005f) / 8.0f); break;
            case 4: v = mix(EffectType::reverb); break;
            case 5: v = mix(EffectType::delay); break;
            case 6: v = (tr.pan + 1.0f) * 0.5f; break;
            default: v = gainToFader(tr.volume); break;
        }
        return juce::jlimit(0, 127, juce::roundToInt(v * 127.0f));
    }

    // The pad palette's colour closest to a track's.
    int trackTint(int t) const
    {
        return Launchkey::paletteColour(Palette::trackColour(effectiveColour(owner.song.tracks[(size_t) t])).getARGB() & 0xffffff);
    }

    // Full-colour LED (0..127 each): more steps of brightness than the palette has. Sent after the palette colour, which
    // stays on a keyboard that does not take this message.
    void sendPadRgb(int padId, juce::Colour c)
    {
        const juce::uint8 data[] = { 0x00, 0x20, 0x29, 0x02, 0x13, 0x01, 0x43, (juce::uint8) padId,
                                     (juce::uint8) (c.getRed() / 2), (juce::uint8) (c.getGreen() / 2), (juce::uint8) (c.getBlue() / 2) };
        out->sendMessageNow(juce::MidiMessage::createSysExMessage(data, (int) sizeof(data)));
    }

    // One line of a knob's pop-up (the screen knows plain ASCII only).
    void sendScreenText(int knob, int line, const juce::String& text)
    {
        std::vector<juce::uint8> data { 0x00, 0x20, 0x29, 0x02, 0x13, 0x06, (juce::uint8) (Launchkey::firstKnobCc + knob), (juce::uint8) line };
        for (int i = 0; i < juce::jmin(16, text.length()); ++i)
            data.push_back((juce::uint8) (text[i] >= 32 && text[i] <= 126 ? text[i] : '?'));
        out->sendMessageNow(juce::MidiMessage::createSysExMessage(data.data(), (int) data.size()));
    }

    static juce::String dbText(float gain)
    {
        return gain < 0.001f ? juce::String("-inf dB") : (gain > 1.005f ? "+" : "") + juce::String(20.0f * std::log10(gain), 1) + " dB";
    }

    // What a knob changes and where it stands now.
    juce::String knobValueText(int knob) const
    {
        const auto& tr = owner.song.tracks[(size_t) owner.armedTrack];
        if ((knob == 2 || knob == 3) && !instrumentHasEnvelope(tr.instrument))
            return "not available";
        if (knob == 7)
            return dbText(tr.volume);
        if (knob == 6)
        {
            const int pan = juce::roundToInt(tr.pan * 100.0f);
            return pan == 0 ? juce::String("centre") : (pan < 0 ? "left " : "right ") + juce::String(std::abs(pan)) + " %";
        }
        return juce::String(juce::roundToInt((float) knobPosition(knob) * 100.0f / 127.0f)) + " %";
    }

    void updateScreen()
    {
        const int t = owner.armedTrack;
        if (t < 0 || t >= (int) owner.song.tracks.size())
            return;
        const juce::String title(owner.song.tracks[(size_t) t].name);
        for (int k = 0; k < Launchkey::knobs; ++k)
        {
            const juce::String name(knobNames[k]), value = knobValueText(k), all = title + "\n" + name + "\n" + value;
            if (all == screenShown[k])
                continue;
            screenShown[k] = all;
            sendScreenText(k, 0, title);
            sendScreenText(k, 1, name.substring(0, 1).toUpperCase() + name.substring(1));
            sendScreenText(k, 2, value);
        }
    }

    // Would this track be heard when its turn comes: not muted or silenced by a solo, and with notes to play.
    bool canSound(int t) const
    {
        const auto& tr = owner.song.tracks[(size_t) t];
        if (tr.mute || !owner.timeline.trackSounds(t))
            return false;
        for (const auto& c : tr.clips)
            if (!c.muted && std::any_of(c.notes.begin(), c.notes.end(), [](const Note& n) { return !n.muted; }))
                return true;
        return false;
    }

    // Called on every timer tick: follow the view, and send whatever changed (pad colours, knob positions, buttons).
    void update()
    {
        if (beatShown != owner.beatOpen.load())   // the Beat builder opened or closed: send everything anew
        {
            beatShown = ! beatShown;
            forget();
        }
        if (beatShown)
            return updateBeat();
        if (stepsShown != owner.stepsOpen)   // opened or closed in the app: the keyboard follows
        {
            stepsShown = owner.stepsOpen;
            page = 0;
            sendLayout();
        }

        const int t = owner.armedTrack;
        const bool haveTrack = t >= 0 && t < (int) owner.song.tracks.size();
        const int tint = haveTrack ? trackTint(t) : Launchkey::off;
        const Clip* clip = stepClip();
        // Another track, instrument or clip: if the pads' sound has no beat there, move to one that has.
        if (clip != nullptr)
        {
            const int key = ((t * 1000 + owner.stepSeq.getClip()) * 1000) + (int) owner.song.tracks[(size_t) t].instrument;
            if (key != soundFor)
            {
                soundFor = key;
                sound = Launchkey::soundToShow(clip->notes, sound, isDrumTrack(), contentBeats(*clip));
            }
        }
        // A row clicked or edited on screen: the pads show that sound.
        if (rowUses != owner.stepSeq.rowUses)
        {
            rowUses = owner.stepSeq.rowUses;
            sound = isDrumTrack() ? drumIndex(owner.stepSeq.usedPitch) : juce::jlimit(-48, 48, owner.stepSeq.usedPitch - 60);
        }
        if (stepsShown)
            owner.stepSeq.showRow(stepPitch());   // the Steps view highlights the row the pads show
        const int count = steps();
        page = juce::jlimit(0, (count - 1) / Launchkey::pads, page);
        // The playhead's step: while playing, and while recording (step recording stands still on the next step).
        const bool rolling = owner.sequencer.isPlaying(), armed = owner.sequencer.isRecording() || owner.stepRecording.load();
        // Like the position line, the pads wait for the sound to reach the speakers.
        const double delay = rolling && owner.timeline.latencySeconds ? juce::jlimit(0.0, 0.3, owner.timeline.latencySeconds()) : 0.0;
        const double now = owner.sequencer.getPositionBeats() - delay * owner.song.bpm / 60.0;
        int playStep = -1;
        if (clip != nullptr && (rolling || armed))
        {
            const double pos = now - clip->start;
            if (pos >= -1.0e-9 && pos < clip->length)
                playStep = (int) std::floor(std::fmod(std::max(pos, 0.0), contentBeats(*clip)) / owner.stepSeq.gridBeats() + 1.0e-6);
        }
        else if (clip == nullptr && armed && now >= 0.0)   // no clip to write into yet: the position in the bar
            playStep = (int) std::floor(std::fmod(now, owner.song.barBeats()) / owner.stepSeq.gridBeats() + 1.0e-6);

        // A slow, even swell from 0 to 1 and back every two seconds, whatever the tempo (in steps, to send less).
        const double phase = juce::Time::getMillisecondCounterHiRes() / 2000.0;
        const float breath = std::round((float) (0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * phase)) * 8.0f) / 8.0f;

        const bool drums = drumMode() && ! shiftDown;   // (Shift shows the track pads again)
        if (drums != drumsShown)
        {
            drumsShown = drums;
            forget();
            if (drums && ! shiftDown)
                say("the pads play the drums (Shift + pad: pick a track)");
        }

        for (int i = 0; i < Launchkey::pads; ++i)
        {
            Launchkey::Light light;
            juce::Colour full;   // track pads: the exact colour
            if (stepsShown)
            {
                const int step = page * Launchkey::pads + i;
                light = Launchkey::stepLight(step, count, step == playStep, armed,
                                             clip != nullptr && step < count && noteAt(*clip, step) >= 0, tint);
            }
            else if (drums)
                light.colour = drumColour(i);
            else if (const int k = firstPadTrack() + i; k < (int) owner.song.tracks.size())
            {
                // One pad per track in its colour: the selected one bright, the others faint, muted ones grey.
                // While playing, every track that can be heard breathes slowly and evenly, and pulses more with its notes.
                const bool selected = owner.trackActive && k == t, muted = owner.song.tracks[(size_t) k].mute;
                const float activity = std::round(owner.timeline.trackActivity(k) * 6.0f) / 6.0f;
                const int swatch = juce::jmax(0, effectiveColour(owner.song.tracks[(size_t) k]));
                light.colour = muted ? Launchkey::faint : selected ? trackTint(k) : Launchkey::dimmed(trackTint(k));
                if (muted)
                    full = juce::Colour(selected ? 0xff787878 : 0xff161616);
                else
                {
                    float brightness = selected ? 1.0f : 0.05f;
                    if (rolling && canSound(k))
                        brightness = selected ? 0.45f + 0.15f * breath + 0.4f * activity
                                              : 0.04f + 0.07f * breath + 0.22f * activity;
                    full = Palette::ledColour(swatch).withMultipliedBrightness(brightness);
                }
            }
            const int look = light.colour + (light.pulse ? 256 : 0);
            if (look != padShown[i])
            {
                padShown[i] = look;
                padRgbShown[i] = -1;
                // (the channel says how a step pad shows its colour: 1 steady, 3 pulsing)
                out->sendMessageNow(raw(light.pulse ? 0x92 : 0x90, Launchkey::stepPadNote(i), light.colour));
            }
            if (const int rgb = full.isOpaque() ? (int) (full.getARGB() & 0xffffff) : -1; rgb >= 0 && rgb != padRgbShown[i])
            {
                padRgbShown[i] = rgb;
                sendPadRgb(Launchkey::stepPadNote(i), full);
            }
        }

        for (int k = 0; k < Launchkey::knobs; ++k)
            if (const int v = knobPosition(k); v >= 0 && v != knobShown[k])
            {
                knobShown[k] = v;
                out->sendMessageNow(raw(0xbf, Launchkey::firstKnobCc + k, v));
            }

        updateScreen();

        const int playing = owner.sequencer.isPlaying() ? 21 : 0, recording = owner.sequencer.isRecording() || owner.stepRecording.load() ? 5 : 0;
        if (playing != playShown)     out->sendMessageNow(raw(0xb0, Launchkey::play, playShown = playing));
        if (recording != recordShown) out->sendMessageNow(raw(0xb0, Launchkey::record, recordShown = recording));
    }
};

bool MainComponent::isLaunchkeyDawPort(const juce::String& name) { return isDawPort(name); }

// Opens or drops the keyboard's DAW port as it comes and goes (called with the other MIDI devices).
void MainComponent::rescanLaunchkey()
{
    juce::MidiDeviceInfo input, output;
    for (const auto& d : juce::MidiInput::getAvailableDevices())
        if (isDawPort(d.name) && !disabledMidi.contains(d.identifier))
            input = d;
    for (const auto& d : juce::MidiOutput::getAvailableDevices())
        if (isDawPort(d.name))
            output = d;

    if (launchkey != nullptr && launchkey->inId != input.identifier)
        launchkey.reset();
    if (launchkey == nullptr && input.identifier.isNotEmpty() && output.identifier.isNotEmpty())
    {
        auto device = std::make_shared<LaunchkeyDevice>(*this);
        if (device->open(input, output))
            launchkey = std::move(device);
    }
}

void MainComponent::updateLaunchkey()
{
    // Coming back to the front: take the keyboard back (the pads and knobs are sent again with it). Once more a little
    // later: a browser that is closing may only send its "leave DAW mode" after its window has gone.
    const bool foreground = juce::Process::isForegroundProcess();
    const auto now = juce::Time::getMillisecondCounter();
    if (foreground && ! wasForeground && launchkey != nullptr)
    {
        launchkey->shiftDown = false;   // (its release may have gone unheard)
        launchkey->enterDawMode();
        launchkeyRetakeMs = now + 1500;
    }
    else if (launchkeyRetakeMs != 0 && (juce::int32) (now - launchkeyRetakeMs) >= 0)
    {
        launchkeyRetakeMs = 0;
        if (foreground && launchkey != nullptr)
            launchkey->enterDawMode();
    }
    wasForeground = foreground;

    // A plugin with a keyboard integration of its own (Novation Play) switches DAW mode off when its window closes, while
    // Loopcake stays in front: connect anew a moment later, and once more after that.
    if (pluginWindows.size() < launchkeyPluginWindows)
        launchkeyReconnectMs = now + 800;
    launchkeyPluginWindows = pluginWindows.size();
    if (launchkeyReconnectMs != 0 && (juce::int32) (now - launchkeyReconnectMs) >= 0)
    {
        launchkeyReconnectMs = 0;
        reconnectLaunchkey();
        launchkeyRetakeMs = now + 1500;
    }

    if (launchkey != nullptr)
        launchkey->update();
}

void MainComponent::closeLaunchkey() { launchkey.reset(); }

void MainComponent::reconnectLaunchkey()
{
    launchkey.reset();
    rescanLaunchkey();
}
