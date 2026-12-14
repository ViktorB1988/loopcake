#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
#include "Audio.h"
#include "MidiEvent.h"

// A polyphonic voice allocator: the framework-free replacement for juce::Synthesiser (JUCE 8). It
// follows the same rules, so the audio stays sample-identical: events split a block at their
// position (minimum sub-block 32 samples), a free voice is taken first, otherwise one is stolen
// (oldest first, lowest and top notes protected), same-pitch retrigger, sustain / sostenuto pedals.
namespace engine
{
    // State every voice carries. A voice type derives from this and provides
    //   void startNote(int note, float velocity, int pitchWheel);
    //   void stopNote(bool allowTailOff);          // must call clearCurrentNote() when not tailing off
    //   void pitchWheelMoved(int value);
    //   void prepare(double sampleRate);           // call setSampleRate() inside
    //   void renderNextBlock(AudioView&, int start, int num);
    struct VoiceBase
    {
        int note = -1;                 // currently playing note, -1 = free
        int channel = 0;               // 1..16
        std::uint64_t noteOnTime = 0;
        bool keyDown = false, sustain = false, sostenuto = false;

        bool isVoiceActive() const { return note >= 0; }
        bool isPlayingButReleased() const { return isVoiceActive() && !(keyDown || sostenuto || sustain); }
        void capRelease(float) {}   // voices with a long release tail override this
        void clearCurrentNote() { note = -1; channel = 0; }
        double getSampleRate() const { return sampleRate; }
        void setSampleRate(double sr) { sampleRate = sr; }

    private:
        double sampleRate = 0.0;
    };

    template <typename Voice>
    class VoicePool
    {
    public:
        template <typename... Args>
        void addVoices(int count, Args&&... args)
        {
            voices.reserve((size_t) count);
            for (int i = 0; i < count; ++i)
                voices.emplace_back(args...);
        }

        void setSampleRate(double sr)
        {
            if (sr != sampleRate)
            {
                allNotesOff(0, false);
                sampleRate = sr;
                for (auto& v : voices)
                    v.prepare(sr);
            }
        }

        void render(AudioView& out, const std::vector<MidiEvent>& midi, int startSample, int numSamples)
        {
            const int targetChannels = out.numChannels;
            size_t it = 0;
            while (it < midi.size() && midi[it].pos < startSample)   // like MidiBuffer::findNextSamplePosition
                ++it;

            bool firstEvent = true;
            for (; numSamples > 0; ++it)
            {
                if (it == midi.size())
                {
                    if (targetChannels > 0) renderVoices(out, startSample, numSamples);
                    return;
                }

                const auto& e = midi[it];
                const int toNext = e.pos - startSample;

                if (toNext >= numSamples)
                {
                    if (targetChannels > 0) renderVoices(out, startSample, numSamples);
                    handleEvent(e);
                    ++it;
                    break;
                }

                if (toNext < (firstEvent ? 1 : minimumSubBlockSize))
                {
                    handleEvent(e);
                    continue;
                }

                firstEvent = false;
                if (targetChannels > 0) renderVoices(out, startSample, toNext);
                handleEvent(e);
                startSample += toNext;
                numSamples -= toNext;
            }

            for (; it < midi.size(); ++it)
                handleEvent(midi[it]);
        }

        void allNotesOff(int midiChannel, bool allowTailOff)
        {
            for (auto& v : voices)
                if (midiChannel <= 0 || v.channel == midiChannel)
                    v.stopNote(allowTailOff);
            sustainDown.fill(false);
        }

    private:
        static constexpr int minimumSubBlockSize = 32;

        void renderVoices(AudioView& out, int start, int num)
        {
            for (auto& v : voices)
                v.renderNextBlock(out, start, num);
        }

        void handleEvent(const MidiEvent& m)
        {
            const int ch = (m.status & 15) + 1;
            if (m.isNoteOn())
                noteOn(ch, m.note(), (float) m.velocity() * (1.0f / 127.0f));
            else if (m.isNoteOff())
                noteOff(ch, m.note());
            else if (m.isAllNotesOff() || m.isAllSoundOff())
                allNotesOff(ch, true);
            else if ((m.status & 0xF0) == 0xE0)
            {
                const int wheel = m.data1 | (m.data2 << 7);
                lastPitchWheel[(size_t) ch - 1] = wheel;
                for (auto& v : voices)
                    if (v.channel == ch)
                        v.pitchWheelMoved(wheel);
            }
            else if ((m.status & 0xF0) == 0xB0)
            {
                if (m.data1 == 119)
                {
                    for (auto& v : voices)
                        if (v.channel == ch && v.isPlayingButReleased())
                            v.capRelease(clipEndReleaseSeconds);
                }
                else if (m.data1 == 0x40) sustainPedal(ch, m.data2 >= 64);
                else if (m.data1 == 0x42) sostenutoPedal(ch, m.data2 >= 64);
            }
        }

        void noteOn(int ch, int note, float velocity)
        {
            for (auto& v : voices)   // a note that still rings (sustain pedal) is stopped first
                if (v.note == note && v.channel == ch)
                    v.stopNote(true);

            Voice* voice = findFreeVoice(note);
            if (voice == nullptr)
                return;

            if (voice->isVoiceActive())
                voice->stopNote(false);

            voice->note = note;
            voice->channel = ch;
            voice->noteOnTime = ++lastNoteOnCounter;
            voice->keyDown = true;
            voice->sostenuto = false;
            voice->sustain = sustainDown[(size_t) ch];
            voice->startNote(note, velocity, lastPitchWheel[(size_t) ch - 1]);
        }

        void noteOff(int ch, int note)
        {
            for (auto& v : voices)
                if (v.note == note && v.channel == ch)
                {
                    v.keyDown = false;
                    if (!(v.sustain || v.sostenuto))
                        v.stopNote(true);
                }
        }

        void sustainPedal(int ch, bool down)
        {
            if (down)
            {
                sustainDown[(size_t) ch] = true;
                for (auto& v : voices)
                    if (v.channel == ch && v.keyDown)
                        v.sustain = true;
            }
            else
            {
                for (auto& v : voices)
                    if (v.channel == ch)
                    {
                        v.sustain = false;
                        if (!(v.keyDown || v.sostenuto))
                            v.stopNote(true);
                    }
                sustainDown[(size_t) ch] = false;
            }
        }

        void sostenutoPedal(int ch, bool down)
        {
            for (auto& v : voices)
                if (v.channel == ch)
                {
                    if (down) v.sostenuto = true;
                    else if (v.sostenuto) v.stopNote(true);
                }
        }

        Voice* findFreeVoice(int note)
        {
            for (auto& v : voices)
                if (!v.isVoiceActive())
                    return &v;
            return findVoiceToSteal(note);
        }

        Voice* findVoiceToSteal(int note)
        {
            if (voices.empty())
                return nullptr;

            Voice* low = nullptr;   // lowest and highest sounding notes that are not released are protected
            Voice* top = nullptr;
            usable.clear();
            for (auto& v : voices)
            {
                usable.push_back(&v);
                if (!v.isPlayingButReleased())
                {
                    if (low == nullptr || v.note < low->note) low = &v;
                    if (top == nullptr || v.note > top->note) top = &v;
                }
            }
            std::sort(usable.begin(), usable.end(), [](const Voice* a, const Voice* b) { return a->noteOnTime < b->noteOnTime; });

            if (top == low)
                top = nullptr;

            for (auto* v : usable) if (v->note == note) return v;
            for (auto* v : usable) if (v != low && v != top && v->isPlayingButReleased()) return v;
            for (auto* v : usable) if (v != low && v != top && !v->keyDown) return v;
            for (auto* v : usable) if (v != low && v != top) return v;
            return top != nullptr ? top : low;
        }

        std::vector<Voice> voices;
        std::vector<Voice*> usable;
        std::array<bool, 17> sustainDown {};
        std::array<int, 16> lastPitchWheel = [] { std::array<int, 16> a; a.fill(0x2000); return a; }();
        std::uint64_t lastNoteOnCounter = 0;
        double sampleRate = 0.0;
    };
}
