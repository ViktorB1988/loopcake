#pragma once

// Linear ADSR envelope. Ported from juce::ADSR (JUCE 8, Raw Material Software) so that the output is
// sample-identical to the version the app used before the engine was made framework-free.
namespace engine
{
    class Adsr
    {
    public:
        struct Parameters
        {
            Parameters() = default;
            Parameters(float a, float d, float s, float r) : attack(a), decay(d), sustain(s), release(r) {}
            float attack = 0.1f, decay = 0.1f, sustain = 1.0f, release = 0.1f;
        };

        void setParameters(const Parameters& p) { parameters = p; recalculateRates(); }
        bool isActive() const { return state != State::idle; }
        void setSampleRate(double sr) { sampleRate = sr; }

        void reset() { envelopeVal = 0.0f; state = State::idle; }

        void noteOn()
        {
            if (attackRate > 0.0f)       state = State::attack;
            else if (decayRate > 0.0f)   { envelopeVal = 1.0f; state = State::decay; }
            else                         { envelopeVal = parameters.sustain; state = State::sustain; }
        }

        void noteOff()
        {
            if (state != State::idle)
            {
                if (parameters.release > 0.0f)
                {
                    releaseRate = (float) (envelopeVal / (parameters.release * sampleRate));
                    state = State::release;
                }
                else
                    reset();
            }
        }

        // Makes a release that is already running finish within `seconds` at the latest (never slower than it was).
        void capRelease(float seconds)
        {
            if (state == State::release && seconds > 0.0f && envelopeVal > releaseRate * (float) (seconds * sampleRate))
                releaseRate = (float) (envelopeVal / (seconds * sampleRate));
        }

        float getNextSample()
        {
            switch (state)
            {
                case State::idle: return 0.0f;
                case State::attack:
                    envelopeVal += attackRate;
                    if (envelopeVal >= 1.0f) { envelopeVal = 1.0f; goToNextState(); }
                    break;
                case State::decay:
                    envelopeVal -= decayRate;
                    if (envelopeVal <= parameters.sustain) { envelopeVal = parameters.sustain; goToNextState(); }
                    break;
                case State::sustain:
                    envelopeVal = parameters.sustain;
                    break;
                case State::release:
                    envelopeVal -= releaseRate;
                    if (envelopeVal <= 0.0f) goToNextState();
                    break;
            }
            return envelopeVal;
        }

    private:
        void recalculateRates()
        {
            auto getRate = [](float distance, float timeInSeconds, double sr)
            {
                return timeInSeconds > 0.0f ? (float) (distance / (timeInSeconds * sr)) : -1.0f;
            };

            attackRate  = getRate(1.0f, parameters.attack, sampleRate);
            decayRate   = getRate(1.0f - parameters.sustain, parameters.decay, sampleRate);
            releaseRate = getRate(parameters.sustain, parameters.release, sampleRate);

            if ((state == State::attack && attackRate <= 0.0f)
                || (state == State::decay && (decayRate <= 0.0f || envelopeVal <= parameters.sustain))
                || (state == State::release && releaseRate <= 0.0f))
                goToNextState();
        }

        void goToNextState()
        {
            if (state == State::attack)  { state = (decayRate > 0.0f ? State::decay : State::sustain); return; }
            if (state == State::decay)   { state = State::sustain; return; }
            if (state == State::release) reset();
        }

        enum class State { idle, attack, decay, sustain, release };
        State state = State::idle;
        Parameters parameters;
        double sampleRate = 44100.0;
        float envelopeVal = 0.0f, attackRate = 0.0f, decayRate = 0.0f, releaseRate = 0.0f;
    };
}
