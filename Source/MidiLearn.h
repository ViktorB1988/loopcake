#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// A MIDI message (control change or note) bound to an action, remembered per input device.
struct MidiBinding
{
    juce::String device;     // MIDI input identifier: the same message from another device does not match
    int channel = 1;
    bool isNote = false;
    int number = 0;
    bool valid = false;
};

namespace MidiLearn
{
    enum Action { cutoff, resonance, volume, pan, tempo,            // continuous (CC)
                  playStop, record, rewind, metronome, nextTrack, previousTrack,   // triggers (CC press or note)
                  numActions };

    inline const char* actionName(int a)
    {
        static const char* names[] = { "Cutoff / Tone (active track)", "Resonance / Decay (active track)", "Track volume (active track)",
                                       "Track pan (active track)", "Tempo", "Play / stop", "Record", "Back to start",
                                       "Metronome on/off", "Next track", "Previous track" };
        return names[a];
    }
    inline bool isContinuous(int a) { return a <= tempo; }

    inline juce::String describe(const MidiBinding& b)
    {
        if (!b.valid) return "not assigned";
        return juce::String(b.isNote ? "Note " : "CC ") + juce::String(b.number) + "  (ch " + juce::String(b.channel) + ")";
    }
}

// The "MIDI learn" dialog: one row per action with Learn and Clear buttons.
class MidiLearnComponent : public juce::Component
{
public:
    MidiLearnComponent();
    ~MidiLearnComponent() override { if (onClosed) onClosed(); }

    std::function<void(int action)> onLearn;     // start / cancel listening for this action
    std::function<void(int action)> onClear;
    std::function<void()> onClosed;

    // Refresh the texts: current bindings, which action is listening (-1 = none), last message seen.
    void update(const MidiBinding* bindings, int learning, const juce::String& lastMessage);

    void resized() override;

private:
    struct Row
    {
        juce::Label name, binding;
        juce::TextButton learn { "Learn" }, clear { "Clear" };
    };
    juce::OwnedArray<Row> rows;
    juce::Label hint, last;
};
