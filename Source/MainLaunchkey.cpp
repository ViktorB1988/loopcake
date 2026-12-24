// Novation Launchkey MK4 in DAW mode: pads as drum pads or step sequencer (lit), knobs for the track's sound,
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
}

struct MainComponent::LaunchkeyDevice : private juce::MidiInputCallback
{
    MainComponent& owner;
    std::unique_ptr<juce::MidiInput> in;
    std::unique_ptr<juce::MidiOutput> out;
    juce::String inId;

    bool shiftDown = false;
    bool stepsShown = false;
    int sound = 0;        // step sequencer: which drum sound, or (other instruments) semitones above middle C
    int page = 0;         // step sequencer: which 16 steps
    int soundFor = -1;    // the track, instrument and clip that sound was last checked against
    int rowUses = 0;      // how often a row had been used in the Steps view when the pads last followed it
    bool held[Launchkey::pads] {};
    int padShown[Launchkey::pads];
    int knobShown[Launchkey::knobs];
    int playShown = -1, recordShown = -1;

    explicit LaunchkeyDevice(MainComponent& o) : owner(o) { forget(); }

    ~LaunchkeyDevice() override
    {
        if (in != nullptr)
            in->stop();
        for (int i = 0; i < Launchkey::pads; ++i)   // unplugged with a pad down: its note would hang
            if (held[i])
                owner.handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOff(1, Launchkey::drumPadNote(i)));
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
        out->sendMessageNow(raw(0x9f, 0x0c, 0x7f));   // DAW mode
        out->sendMessageNow(raw(0xb6, 0x54, 1));      // the drum pads report to us too, and we colour them
        stepsShown = owner.stepsOpen;
        sendLayout();
        return true;
    }

    void forget()
    {
        std::fill(std::begin(padShown), std::end(padShown), -1);
        std::fill(std::begin(knobShown), std::end(knobShown), -1);
        playShown = recordShown = -1;
    }

    void sendLayout()
    {
        out->sendMessageNow(raw(0xb6, 0x1d, stepsShown ? Launchkey::dawLayout : Launchkey::drumLayout));
        forget();
    }

    // MIDI thread. Drum pads play at once; everything else is handled on the message thread.
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) override
    {
        if (m.getRawDataSize() != 3)
            return;
        const auto* d = m.getRawData();
        const auto e = Launchkey::parse(d[0], d[1], d[2]);
        if (e.kind == Launchkey::Kind::none)
            return;
        if (e.kind == Launchkey::Kind::drumPad)
            owner.handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOn(1, Launchkey::drumPadNote(e.index), (juce::uint8) e.value));
        else if (e.kind == Launchkey::Kind::drumPadUp)
            owner.handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOff(1, Launchkey::drumPadNote(e.index)));
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(&owner), e]
        {
            if (safe != nullptr && safe->launchkey != nullptr)
                safe->launchkey->handle(e);
        });
    }

    void handle(const Launchkey::Event& e)
    {
        // While a song is exported the export drives the engine: only let go of what is held.
        if (owner.exporting && e.kind != Launchkey::Kind::drumPadUp && !(e.kind == Launchkey::Kind::button && e.index == Launchkey::shift))
            return;
        switch (e.kind)
        {
            case Launchkey::Kind::drumPad:   held[e.index] = true;  break;
            case Launchkey::Kind::drumPadUp: held[e.index] = false; break;
            case Launchkey::Kind::stepPad:   toggleStep(e.index);   break;
            case Launchkey::Kind::knob:      turn(e.index, (float) e.value / 127.0f);
                // Not sent back to the knob being turned: pan's dead centre would pull it back again and again.
                knobShown[e.index] = knobPosition(e.index);
                break;
            case Launchkey::Kind::button:    press(e.index, e.value > 0); break;
            case Launchkey::Kind::padLayout:   // switched on the keyboard: the app follows
                if (e.index == Launchkey::dawLayout && !owner.stepsOpen)       { stepsShown = true;  owner.openSteps();  forget(); }
                else if (e.index == Launchkey::drumLayout && owner.stepsOpen)  { stepsShown = false; owner.closeSteps(); forget(); }
                break;
            case Launchkey::Kind::none: break;
        }
        update();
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
        say("steps of " + (isDrumTrack() ? juce::String(drumName(drumIndex(pitch))) : juce::MidiMessage::getMidiNoteName(pitch, true, true, 4)));
    }

    void press(int button, bool down)
    {
        using namespace Launchkey;
        if (button == shift)
        {
            shiftDown = down;
            return;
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
            case padUp:      if (owner.stepsOpen && !shiftDown) changeSound(1);  else changeTrack(-1); break;
            case padDown:    if (owner.stepsOpen && !shiftDown) changeSound(-1); else changeTrack(1);  break;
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
        static const char* names[] = { "cutoff / tone", "resonance / decay", "attack", "release", "reverb", "delay", "pan", "volume" };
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
        say(juce::String(names[knob]) + "  " + juce::String(juce::roundToInt(v * 100.0f)) + " %");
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
            default: v = tr.volume; break;
        }
        return juce::jlimit(0, 127, juce::roundToInt(v * 127.0f));
    }

    // Called on every timer tick: follow the view, and send whatever changed (pad colours, knob positions, buttons).
    void update()
    {
        if (stepsShown != owner.stepsOpen)   // opened or closed in the app: the keyboard follows
        {
            stepsShown = owner.stepsOpen;
            page = 0;
            sendLayout();
        }

        const int t = owner.armedTrack;
        const bool haveTrack = t >= 0 && t < (int) owner.song.tracks.size();
        const int tint = haveTrack ? Launchkey::paletteColour(Palette::trackColour(effectiveColour(owner.song.tracks[(size_t) t])).getARGB() & 0xffffff)
                                   : Launchkey::off;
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
        int playStep = -1;
        if (clip != nullptr && owner.sequencer.isPlaying())
        {
            double pos = owner.sequencer.getPositionBeats() - clip->start;
            if (pos >= 0.0 && pos < clip->length)
                playStep = (int) std::floor(std::fmod(pos, contentBeats(*clip)) / owner.stepSeq.gridBeats());
        }

        for (int i = 0; i < Launchkey::pads; ++i)
        {
            int colour;
            if (stepsShown)
            {
                const int step = page * Launchkey::pads + i;
                colour = step == playStep ? Launchkey::white
                         : clip != nullptr && step < count && noteAt(*clip, step) >= 0 ? tint : Launchkey::off;
            }
            else
                colour = held[i] ? Launchkey::white : tint;
            if (colour != padShown[i])
            {
                padShown[i] = colour;
                out->sendMessageNow(stepsShown ? raw(0x90, Launchkey::stepPadNote(i), colour) : raw(0x99, Launchkey::drumPadNote(i), colour));
            }
        }

        for (int k = 0; k < Launchkey::knobs; ++k)
            if (const int v = knobPosition(k); v >= 0 && v != knobShown[k])
            {
                knobShown[k] = v;
                out->sendMessageNow(raw(0xbf, Launchkey::firstKnobCc + k, v));
            }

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
    if (launchkey != nullptr)
        launchkey->update();
}

void MainComponent::closeLaunchkey() { launchkey.reset(); }
