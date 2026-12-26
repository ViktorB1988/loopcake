#pragma once

#include "Adsr.h"
#include "Audio.h"
#include "LayeredVoice.h"
#include "MidiEvent.h"
#include "SynthParams.h"
#include "TptFilter.h"
#include "VoicePool.h"

namespace engine
{
    // Basic subtractive voice: band-limited saw -> low-pass filter -> ADSR.
    class SubtractiveVoice : public VoiceBase
    {
    public:
        explicit SubtractiveVoice(const SynthParams& p);

        void prepare(double newRate);
        void startNote(int midiNote, float velocity, int pitchWheel);
        void stopNote(bool allowTailOff);
        void capRelease(float seconds) { adsr.capRelease(seconds); }
        void pitchWheelMoved(int newValue);
        void renderNextBlock(AudioView&, int startSample, int numSamples);
        void setPitchRatio(double r) { if (r != pitchRatio) { pitchRatio = r; updateIncrement(); } }

    private:
        void updateIncrement();

        const SynthParams& params;
        TptFilter filter;
        Adsr adsr;
        double phase = 0.0, increment = 0.0;
        double baseFreq = 440.0, bendSemitones = 0.0;
        double pitchRatio = 1.0;
        float level = 0.0f;
    };

    inline const SynthParams* patchParams(const SynthParams& p) { return &p; }

    // Owns the voices and turns MIDI events into audio. Called from the audio thread.
    class SynthEngine
    {
    public:
        SynthEngine();

        SynthParams params;   // must be declared before the voices that reference it

        void prepare(double sampleRate);
        void render(AudioView& buffer, const std::vector<MidiEvent>& midi, int startSample, int numSamples);
        void allNotesOff() { pool.allNotesOff(0, true); }
        void hardOff() { pool.allNotesOff(0, false); }   // cut everything at once (no release tail)

    private:
        VoicePool<LayeredVoice<SubtractiveVoice>> pool;
    };
}
