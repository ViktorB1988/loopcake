#pragma once

#include <functional>
#include <memory>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Song.h"
#include "Palette.h"
#include "ToneBox.h"
#include "EnvPanel.h"
#include "ArpPanel.h"
#include "EffectInfo.h"

// Side panel for the sound of the highlighted clip(s): tone + envelope, pan and arpeggiator.
// Every section has an "Override" switch. Off: the clip follows its lane / track (their values are shown greyed out).
// On: the clip has settings of its own. The panel only shows and reports; MainComponent changes the song.
class ClipSoundPanel : public juce::Component
{
public:
    static constexpr int minWidth = 270, maxWidth = 640;
    static constexpr int gripW = 12;               // the strip at the left edge that is dragged to change the width
    int panelWidth = 316;                          // dragged at the left edge

    struct Values { float cutoff = 0.65f, resonance = 0.1f; Env env; float pan = 0.0f; Arp arp; };
    struct Info
    {
        bool any = false;                 // false: no clip highlighted
        juce::String title;               // "Clip: Lead" / "3 clips"
        Instrument instrument = Instrument::synth;
        Values inherited, own;            // what the clip follows / what it has of its own (first highlighted clip)
        static constexpr int numSections = 4;        // tone + envelope, pan, ARP, effects
        std::vector<EffectSlot> fx;                  // the effects shown: the clip's own ones, or what it follows (built-in only)
        bool on[4] = { false, false, false, false };        // override switched on (for all highlighted clips)
        bool partial[4] = { false, false, false, false };   // on for some of the clips only
        juce::String from[4];             // "lane 2" / "the track": what the section follows while it is off
        juce::String signature() const;
    };

    std::function<void(int section, bool on)> onOverride;
    std::function<void(int which, float value)> onTone;   // 0 cutoff / tone, 1 resonance / decay
    std::function<void(const Env&)> onEnv;
    std::function<void(float)> onPan;
    std::function<void(const Arp&)> onArp;
    std::function<void(EffectType)> onFxAdd;
    std::function<void(int slot)> onFxRemove;
    std::function<void(int slot, bool bypass)> onFxBypass;
    std::function<void(int slot, int param, float value)> onFxParam;
    std::function<void()> onClose;
    std::function<void(int)> onWidth;              // the left edge is being dragged: the owner makes room

    ClipSoundPanel()
    {
        title.setColour(juce::Label::textColourId, Palette::text);
        title.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        addAndMakeVisible(title);
        close.setButtonText(juce::String::fromUTF8("\xc3\x97"));
        close.setTooltip("Close");
        close.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible(close);
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(true, false);
        viewport.getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, Palette::toolButton.withAlpha(0.55f));   // the app's pink instead of the default blue
        viewport.getVerticalScrollBar().setColour(juce::ScrollBar::trackColourId, Palette::rollBg);
        addAndMakeVisible(viewport);
    }

    // Rebuilds the panel for what is highlighted now. (Not while a control of the panel is being dragged.)
    void show(const Info& i)
    {
        const auto sig = i.signature();
        if (sig == shownSignature)
            return;
        if (isMouseButtonDownAnywhere() && isMouseOverOrDragging(true) && !shownSignature.isEmpty() && i.any)
            return;
        shownSignature = sig;
        build(i);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::bg);
        g.setColour(Palette::gridBar.withAlpha(0.45f));
        g.fillRect(0, 0, 1, getHeight());
    }

    void mouseMove(const juce::MouseEvent& e) override { setMouseCursor(e.x <= gripW ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor); }
    void mouseDown(const juce::MouseEvent& e) override { dragging = e.x <= gripW; startScreenX = e.getScreenX(); startWidth = getWidth(); }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragging && onWidth)
            onWidth(juce::jlimit(minWidth, maxWidth, startWidth - (e.getScreenX() - startScreenX)));
    }
    void mouseUp(const juce::MouseEvent&) override { dragging = false; }

    void resized() override
    {
        auto r = getLocalBounds().reduced(10, 8);
        auto head = r.removeFromTop(26);
        close.setBounds(head.removeFromRight(26));
        title.setBounds(head);
        viewport.setBounds(getLocalBounds().withTrimmedTop(40).withTrimmedLeft(gripW));
        layoutContent();
    }

private:
    // The built-in effects of a clip: a card per effect (name, bypass, remove, three sliders) and an "Add effect" button.
    struct FxList : juce::Component
    {
        std::function<void(EffectType)> onAdd;
        std::function<void(int)> onRemove;
        std::function<void(int, bool)> onBypass;
        std::function<void(int, int, float)> onParam;

        explicit FxList(const std::vector<EffectSlot>& list) : fx(list)
        {
            for (int n = 0; n < (int) fx.size(); ++n)
            {
                auto row = std::make_unique<Card>();
                const auto& info = effectInfo(fx[(size_t) n].type);
                row->name.setText(info.name, juce::dontSendNotification);
                row->name.setColour(juce::Label::textColourId, Palette::text);
                row->name.setFont(juce::FontOptions(13.0f, juce::Font::bold));
                row->bypass.setButtonText("On");
                row->bypass.setToggleState(!fx[(size_t) n].bypass, juce::dontSendNotification);
                row->bypass.setColour(juce::ToggleButton::textColourId, Palette::text);
                row->bypass.setColour(juce::ToggleButton::tickColourId, Palette::accent);
                row->bypass.onClick = [this, n, b = &row->bypass] { if (onBypass) onBypass(n, !b->getToggleState()); };
                row->remove.setButtonText(juce::String::fromUTF8("\xc3\x97"));
                row->remove.setTooltip("Remove this effect");
                row->remove.onClick = [this, n] { if (onRemove) onRemove(n); };
                for (int k = 0; k < 3; ++k)
                {
                    row->label[k].setText(info.params[k], juce::dontSendNotification);
                    row->label[k].setColour(juce::Label::textColourId, Palette::dim);
                    row->label[k].setFont(juce::FontOptions(12.0f));
                    row->slider[k].setSliderStyle(juce::Slider::LinearHorizontal);
                    row->slider[k].setRange(0.0, 1.0, 0.001);
                    row->slider[k].setValue(fx[(size_t) n].p[k], juce::dontSendNotification);
                    row->slider[k].setTextBoxStyle(juce::Slider::TextBoxRight, false, 52, 18);
                    row->slider[k].textFromValueFunction = [t = fx[(size_t) n].type, k](double v) { return effectParamText(t, k, (float) v); };
                    row->slider[k].updateText();
                    row->slider[k].setColour(juce::Slider::trackColourId, Palette::accent);
                    row->slider[k].setColour(juce::Slider::textBoxTextColourId, Palette::text);
                    row->slider[k].setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
                    row->slider[k].onValueChange = [this, n, k, sl = &row->slider[k]] { if (onParam) onParam(n, k, (float) sl->getValue()); };
                    row->addAndMakeVisible(row->label[k]);
                    row->addAndMakeVisible(row->slider[k]);
                }
                row->addAndMakeVisible(row->name);
                row->addAndMakeVisible(row->bypass);
                row->addAndMakeVisible(row->remove);
                addAndMakeVisible(*row);
                cards.push_back(std::move(row));
            }
            add.setButtonText("+ Add effect");
            add.setEnabled((int) fx.size() < maxEffects);
            add.onClick = [this]
            {
                juce::PopupMenu m;
                const EffectType types[] = { EffectType::delay, EffectType::reverb, EffectType::chorus, EffectType::distortion, EffectType::compressor };
                for (int k = 0; k < 5; ++k)
                    m.addItem(k + 1, effectInfo(types[k]).name);
                m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&add), [this, types](int r)
                {
                    if (r > 0 && onAdd) onAdd(types[r - 1]);
                });
            };
            addAndMakeVisible(add);
            setSize(240, (int) fx.size() * cardH + 36);
        }

        void paint(juce::Graphics& g) override { g.fillAll(Palette::bg); }

        void resized() override
        {
            auto r = getLocalBounds().reduced(4, 0);
            for (auto& c : cards)
                c->setBounds(r.removeFromTop(cardH));
            add.setBounds(r.removeFromTop(28).reduced(4, 2));
        }

    private:
        static constexpr int cardH = 108;
        struct Card : juce::Component
        {
            juce::Label name, label[3];
            juce::ToggleButton bypass;
            juce::TextButton remove;
            juce::Slider slider[3];
            void paint(juce::Graphics& g) override
            {
                g.setColour(Palette::control.withAlpha(0.35f));
                g.fillRoundedRectangle(getLocalBounds().reduced(2, 2).toFloat(), 5.0f);
            }
            void resized() override
            {
                auto r = getLocalBounds().reduced(8, 6);
                auto head = r.removeFromTop(24);
                remove.setBounds(head.removeFromRight(24));
                bypass.setBounds(head.removeFromRight(52));
                name.setBounds(head);
                for (int k = 0; k < 3; ++k)
                {
                    auto row = r.removeFromTop(24);
                    label[k].setBounds(row.removeFromLeft(70));
                    slider[k].setBounds(row);
                }
            }
        };
        std::vector<EffectSlot> fx;
        std::vector<std::unique_ptr<Card>> cards;
        juce::TextButton add;
    };

    struct Section
    {
        juce::ToggleButton toggle;
        juce::Label hint, heading;
        std::unique_ptr<juce::Component> body;   // a holder with the controls
        int bodyH = 0;
        std::vector<std::unique_ptr<juce::Component>> parts;
    };

    // The controls of one section, one above the other, inside a holder that can be switched off as a whole.
    struct Holder : juce::Component {};

    juce::Label title, message;
    juce::TextButton close;
    juce::Viewport viewport;
    juce::Component content;
    Section sections[4];
    juce::String shownSignature;
    bool dragging = false;
    int startScreenX = 0, startWidth = 0;

    void build(const Info& i)
    {
        for (auto& s : sections)
        {
            s.body.reset();
            s.parts.clear();
            s.toggle.setVisible(false);
            s.hint.setVisible(false);
            s.heading.setVisible(false);
            content.removeChildComponent(&s.heading);
            content.removeChildComponent(&s.toggle);
            content.removeChildComponent(&s.hint);
        }
        title.setText(i.any ? i.title : juce::String("Clip sound"), juce::dontSendNotification);
        message.setVisible(false);
        content.removeChildComponent(&message);   // (the hint for "nothing highlighted" must not keep its room)
        if (!i.any)
        {
            message.setText("Highlight a clip to give it a sound of its own: tone, envelope, pan or arpeggiator.\nWhat is not overridden follows the clip's lane or track.", juce::dontSendNotification);
            message.setJustificationType(juce::Justification::topLeft);
            message.setColour(juce::Label::textColourId, Palette::dim);
            content.addAndMakeVisible(message);
            layoutContent();
            return;
        }

        const char* names[4] = { "Tone and envelope", "Pan", "Arpeggiator", "Effects" };
        for (int k = 0; k < 4; ++k)
        {
            auto& s = sections[k];
            s.toggle.setButtonText("Override");
            s.heading.setText(names[k], juce::dontSendNotification);
            s.heading.setColour(juce::Label::textColourId, Palette::text);
            s.heading.setFont(juce::FontOptions(14.0f, juce::Font::bold));
            s.toggle.setToggleState(i.on[k], juce::dontSendNotification);
            s.toggle.setColour(juce::ToggleButton::textColourId, Palette::text);
            s.toggle.setColour(juce::ToggleButton::tickColourId, Palette::accent);
            s.toggle.setTooltip(i.partial[k] ? "Overridden for some of the highlighted clips" : "Override this for the clip(s)");
            s.toggle.onClick = [this, k] { if (onOverride) onOverride(k, sections[k].toggle.getToggleState()); };
            s.hint.setText(i.on[k] ? juce::String(i.partial[k] ? "some clips override" : "own settings")
                                   : juce::String(i.partial[k] ? "some clips override" : "from " + i.from[k]), juce::dontSendNotification);
            s.hint.setColour(juce::Label::textColourId, i.on[k] ? Palette::accent : Palette::dim);
            s.hint.setJustificationType(juce::Justification::centredLeft);
            s.hint.setFont(juce::FontOptions(12.0f));

            const Values& v = i.on[k] ? i.own : i.inherited;
            auto holder = std::make_unique<Holder>();
            if (k == 0)
            {
                auto tone = std::make_unique<ToneBox>(i.instrument == Instrument::synth, v.cutoff, v.resonance);
                tone->onChange = [this](int which, float value) { if (onTone) onTone(which, value); };
                auto env = std::make_unique<EnvPanel>(v.env, instrumentDefaultEnv(i.instrument, v.resonance), instrumentHasEnvelope(i.instrument));
                env->onChange = [this](const Env& e) { if (onEnv) onEnv(e); };
                holder->setSize(tone->getWidth(), tone->getHeight() + env->getHeight());
                tone->setTopLeftPosition(0, 0);
                env->setTopLeftPosition(0, tone->getHeight());
                holder->addAndMakeVisible(*tone);
                holder->addAndMakeVisible(*env);
                s.parts.push_back(std::move(tone));
                s.parts.push_back(std::move(env));
            }
            else if (k == 1)
            {
                struct PanBox : juce::Component
                {
                    juce::Label label;
                    juce::Slider slider;
                    std::function<void(float)> onChange;
                    explicit PanBox(float pan)
                    {
                        setSize(240, 40);
                        label.setText("Pan", juce::dontSendNotification);
                        label.setColour(juce::Label::textColourId, Palette::text);
                        addAndMakeVisible(label);
                        slider.setSliderStyle(juce::Slider::LinearHorizontal);
                        slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
                        slider.setRange(-1.0, 1.0, 0.01);
                        slider.setDoubleClickReturnValue(true, 0.0);
                        slider.setValue(pan, juce::dontSendNotification);
                        slider.setColour(juce::Slider::trackColourId, Palette::accent);
                        slider.onValueChange = [this] { if (onChange) onChange((float) slider.getValue()); };
                        addAndMakeVisible(slider);
                    }
                    void paint(juce::Graphics& g) override { g.fillAll(Palette::bg); }
                    void resized() override
                    {
                        auto r = getLocalBounds().reduced(12, 8);
                        label.setBounds(r.removeFromLeft(50));
                        slider.setBounds(r);
                    }
                };
                auto pan = std::make_unique<PanBox>(v.pan);
                pan->onChange = [this](float p) { if (onPan) onPan(p); };
                holder->setSize(pan->getWidth(), pan->getHeight());
                holder->addAndMakeVisible(*pan);
                s.parts.push_back(std::move(pan));
            }
            else if (k == 3)
            {
                auto list = std::make_unique<FxList>(i.fx);
                list->onAdd = [this](EffectType t) { if (onFxAdd) onFxAdd(t); };
                list->onRemove = [this](int n) { if (onFxRemove) onFxRemove(n); };
                list->onBypass = [this](int n, bool b) { if (onFxBypass) onFxBypass(n, b); };
                list->onParam = [this](int n, int p, float v2) { if (onFxParam) onFxParam(n, p, v2); };
                holder->setSize(list->getWidth(), list->getHeight());
                holder->addAndMakeVisible(*list);
                s.parts.push_back(std::move(list));
            }
            else
            {
                auto arp = std::make_unique<ArpPanel>(v.arp);
                arp->onChange = [this](const Arp& a) { if (onArp) onArp(a); };
                holder->setSize(arp->getWidth(), arp->getHeight());
                holder->addAndMakeVisible(*arp);
                s.parts.push_back(std::move(arp));
            }
            holder->setEnabled(i.on[k]);
            holder->setAlpha(i.on[k] ? 1.0f : 0.45f);
            s.bodyH = holder->getHeight();
            s.body = std::move(holder);
            content.addAndMakeVisible(s.toggle);
            content.addAndMakeVisible(s.hint);
            content.addAndMakeVisible(s.heading);
            content.addAndMakeVisible(*s.body);
        }
        layoutContent();
    }

    void layoutContent()
    {
        const int w = getWidth() - gripW - (viewport.isVerticalScrollBarShown() ? viewport.getScrollBarThickness() : 0);
        int y = 4;
        if (message.getParentComponent() == &content)
        {
            message.setBounds(12, y, w - 24, 90);
            y += 100;
        }
        for (auto& s : sections)
        {
            if (s.body == nullptr)
                continue;
            auto row = juce::Rectangle<int>(10, y, w - 20, 24);
            s.toggle.setBounds(row.removeFromRight(92));
            s.heading.setBounds(row.removeFromLeft(juce::jmin(row.getWidth() / 2, 120)));
            s.hint.setBounds(row);
            y += 28;
            const int bw = juce::jmax(200, w - 20);   // the controls stretch with the panel
            s.body->setBounds(10, y, bw, s.bodyH);
            int py = 0;
            for (auto& part : s.parts)
            {
                part->setBounds(0, py, bw, part->getHeight());
                py += part->getHeight();
            }
            y += s.bodyH + 14;
        }
        content.setSize(w, y);
    }
};

inline juce::String ClipSoundPanel::Info::signature() const
{
    juce::String s = juce::String(any ? 1 : 0) + "|" + title + "|" + juce::String((int) instrument);
    auto add = [&s](const Values& v)
    {
        s << "|" << v.cutoff << "," << v.resonance << "," << v.pan << "," << (int) v.env.custom << "," << v.env.attack << "," << v.env.decay << "," << v.env.sustain
          << "," << v.env.release << "," << (int) v.arp.on << "," << v.arp.pattern << "," << v.arp.rate << "," << v.arp.octaves << "," << v.arp.gate;
    };
    add(inherited);
    add(own);
    for (int k = 0; k < numSections; ++k)
        s << "|" << (int) on[k] << (int) partial[k] << from[k];
    for (const auto& e : fx)
        s << "|" << (int) e.type << (int) e.bypass << e.p[0] << "," << e.p[1] << "," << e.p[2];
    return s;
}
