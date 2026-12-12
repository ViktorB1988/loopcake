#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Song.h"

// Envelope (ADSR) popup of one track: a draggable curve plus four sliders.
class EnvPanel : public juce::Component
{
public:
    std::function<void(const Env&)> onChange;

    // `current` is the track's envelope; `defaults` is the instrument's own (shown until you change something).
    EnvPanel(const Env& current, const Env& defaults, bool supported) : env(current.custom ? current : defaults), usable(supported), instrumentEnv(defaults)
    {
        setSize(280, supported ? 330 : 90);
        if (!supported)
        {
            note.setText("The envelope is available for the synth and the built-in sounds (not for the drum machine, the piano and VST plugins).",
                         juce::dontSendNotification);
            note.setJustificationType(juce::Justification::topLeft);
            addAndMakeVisible(note);
            return;
        }

        graph.owner = this;
        addAndMakeVisible(graph);

        auto setup = [this](juce::Slider& s, juce::Label& l, const char* name, double lo, double hi, double mid, const char* suffix)
        {
            l.setText(name, juce::dontSendNotification);
            addAndMakeVisible(l);
            s.setSliderStyle(juce::Slider::LinearHorizontal);
            s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 62, 20);
            s.setRange(lo, hi, 0.001);
            if (mid > 0.0)
                s.setSkewFactorFromMidPoint(mid);
            s.setTextValueSuffix(suffix);
            addAndMakeVisible(s);
        };
        setup(attack, attackLabel, "Attack", 0.001, 5.0, 0.2, " s");
        setup(decay, decayLabel, "Decay", 0.001, 5.0, 0.3, " s");
        setup(sustain, sustainLabel, "Sustain", 0.0, 1.0, 0.0, "");
        setup(release, releaseLabel, "Release", 0.001, 8.0, 0.4, " s");
        for (auto* s : { &attack, &decay, &sustain, &release })
            s->onValueChange = [this] { fromSliders(); };

        reset.setButtonText("Reset to the instrument's own envelope");
        reset.onClick = [this]
        {
            env = instrumentEnv;
            env.custom = false;
            syncSliders();
            graph.repaint();
            if (onChange) onChange(env);
        };
        addAndMakeVisible(reset);
        syncSliders();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(10);
        if (!usable)
        {
            note.setBounds(r);
            return;
        }
        graph.setBounds(r.removeFromTop(130));
        r.removeFromTop(8);
        auto place = [&](juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop(26);
            l.setBounds(line.removeFromLeft(58));
            s.setBounds(line);
            r.removeFromTop(2);
        };
        place(attackLabel, attack);
        place(decayLabel, decay);
        place(sustainLabel, sustain);
        place(releaseLabel, release);
        r.removeFromTop(6);
        reset.setBounds(r.removeFromTop(26));
    }

private:
    // Time <-> position inside a segment, on a log scale (short times need the room).
    static double toFrac(double t, double tMax) { return juce::jlimit(0.0, 1.0, std::log(juce::jmax(0.002, t) / 0.002) / std::log(tMax / 0.002)); }
    static double fromFrac(double f, double tMax) { return 0.002 * std::pow(tMax / 0.002, juce::jlimit(0.0, 1.0, f)); }

    struct Graph : public juce::Component
    {
        EnvPanel* owner = nullptr;
        int dragging = -1;

        juce::Rectangle<float> box() const { return getLocalBounds().toFloat().reduced(6.0f); }
        float segW() const { return box().getWidth() / 4.0f; }
        juce::Point<float> p1() const { const auto b = box(); return { b.getX() + segW() * (float) toFrac(owner->env.attack, 5.0), b.getY() }; }
        juce::Point<float> p2() const { const auto b = box(); return { b.getX() + segW() + segW() * (float) toFrac(owner->env.decay, 5.0), b.getBottom() - b.getHeight() * owner->env.sustain }; }
        juce::Point<float> p3() const { const auto b = box(); return { b.getX() + 3.0f * segW(), p2().y }; }
        juce::Point<float> p4() const { const auto b = box(); return { b.getX() + 3.0f * segW() + segW() * (float) toFrac(owner->env.release, 8.0), b.getBottom() }; }

        void paint(juce::Graphics& g) override
        {
            const auto b = box();
            g.setColour(juce::Colour(0xff1f1629));
            g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
            g.setColour(juce::Colour(0xff473659));
            for (int i = 1; i < 4; ++i)
                g.drawVerticalLine((int) (b.getX() + segW() * i), b.getY(), b.getBottom());

            juce::Path line;
            line.startNewSubPath(b.getX(), b.getBottom());
            for (auto p : { p1(), p2(), p3(), p4() })
                line.lineTo(p);
            juce::Path fill(line);
            fill.lineTo(p4().x, b.getBottom());
            fill.closeSubPath();
            g.setColour(juce::Colour(0xffff85bd).withAlpha(owner->env.custom ? 0.22f : 0.08f));
            g.fillPath(fill);
            g.setColour(juce::Colour(0xffff85bd).withAlpha(owner->env.custom ? 1.0f : 0.5f));
            g.strokePath(line, juce::PathStrokeType(2.0f));
            for (auto p : { p1(), p2(), p4() })
                g.fillEllipse(p.x - 5.0f, p.y - 5.0f, 10.0f, 10.0f);

            g.setColour(juce::Colour(0xffb9a3c4));
            g.setFont(10.0f);
            const char* names[4] = { "A", "D", "S", "R" };
            for (int i = 0; i < 4; ++i)
                g.drawText(names[i], (int) (b.getX() + segW() * i) + 3, (int) b.getBottom() - 14, 12, 12, juce::Justification::left);
        }

        void mouseDown(const juce::MouseEvent& e) override
        {
            dragging = -1;
            float best = 12.0f;
            const juce::Point<float> pts[3] = { p1(), p2(), p4() };
            for (int i = 0; i < 3; ++i)
                if (const float d = pts[i].getDistanceFrom(e.position); d < best) { best = d; dragging = i; }
            mouseDrag(e);
        }

        void mouseDrag(const juce::MouseEvent& e) override
        {
            if (dragging < 0 || owner == nullptr) return;
            const auto b = box();
            auto& env = owner->env;
            env.custom = true;
            const float seg = segW();
            if (dragging == 0)
                env.attack = (float) fromFrac((e.position.x - b.getX()) / seg, 5.0);
            else if (dragging == 1)
            {
                env.decay = (float) fromFrac((e.position.x - b.getX() - seg) / seg, 5.0);
                env.sustain = juce::jlimit(0.0f, 1.0f, (b.getBottom() - e.position.y) / b.getHeight());
            }
            else
                env.release = (float) fromFrac((e.position.x - b.getX() - 3.0f * seg) / seg, 8.0);
            owner->syncSliders();
            repaint();
            if (owner->onChange) owner->onChange(env);
        }
    };

    Env env;
    bool usable;
    Env instrumentEnv;
    Graph graph;
    juce::Slider attack, decay, sustain, release;
    juce::Label attackLabel, decayLabel, sustainLabel, releaseLabel, note;
    juce::TextButton reset;
    bool syncing = false;

    void syncSliders()
    {
        syncing = true;
        attack.setValue(env.attack, juce::dontSendNotification);
        decay.setValue(env.decay, juce::dontSendNotification);
        sustain.setValue(env.sustain, juce::dontSendNotification);
        release.setValue(env.release, juce::dontSendNotification);
        syncing = false;
    }

    void fromSliders()
    {
        if (syncing) return;
        env.custom = true;
        env.attack = (float) attack.getValue();
        env.decay = (float) decay.getValue();
        env.sustain = (float) sustain.getValue();
        env.release = (float) release.getValue();
        graph.repaint();
        if (onChange) onChange(env);
    }
};
