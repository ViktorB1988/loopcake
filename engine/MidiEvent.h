#pragma once

#include <cstdint>

// A plain MIDI channel message with its position in samples inside the current block.
// The engine core uses this instead of juce::MidiMessage / juce::MidiBuffer.
namespace engine
{
    // When a clip ends and no other clip of the track carries on, sounds that are still fading out finish within this time.
    constexpr float clipEndReleaseSeconds = 0.35f;

    struct MidiEvent
    {
        int pos = 0;
        std::uint8_t status = 0, data1 = 0, data2 = 0;
        std::uint64_t tone = 0;   // a note-on of a drum hit with its own settings (see packDrumTone)

        bool isNoteOn() const  { return (status & 0xF0) == 0x90 && data2 > 0; }
        bool isNoteOff() const { return (status & 0xF0) == 0x80 || ((status & 0xF0) == 0x90 && data2 == 0); }
        bool isAllNotesOff() const { return (status & 0xF0) == 0xB0 && data1 == 123; }
        bool isAllSoundOff() const { return (status & 0xF0) == 0xB0 && data1 == 120; }
        bool isCapRelease() const { return (status & 0xF0) == 0xB0 && data1 == 119; }   // internal: a clip ended, shorten the tails
        int note() const { return data1; }
        int velocity() const { return data2; }   // 0..127

        static MidiEvent noteOn(int channel, int note, int velocity, int pos)
        {
            return { pos, (std::uint8_t) (0x90 | ((channel - 1) & 15)), (std::uint8_t) note, (std::uint8_t) velocity };
        }
        static MidiEvent capRelease(int channel, int pos)
        {
            return { pos, (std::uint8_t) (0xB0 | ((channel - 1) & 15)), 119, 0 };
        }
        static MidiEvent noteOff(int channel, int note, int pos)
        {
            return { pos, (std::uint8_t) (0x80 | ((channel - 1) & 15)), (std::uint8_t) note, 0 };
        }
    };
}
