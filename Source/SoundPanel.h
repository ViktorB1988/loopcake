#pragma once

#include <array>
#include <functional>
#include <memory>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Song.h"
#include "../engine/InstrumentExtras.h"
#include "Palette.h"
#include "EffectsPanel.h"

// The sound of the highlighted track in one view. Left, at a fixed place: envelope, filter, glide, pitch LFO,
// second oscillator, unison and volume. Right of the divider: its effect chain. Values are 0..1 and written
// straight into the track.
class SoundPanel : public juce::Component
{
public:
    static constexpr int height = 270;

    std::function<Track*()> track;                          // the highlighted track (nullptr: none)
    std::function<void(const juce::String& key)> onEdit;    // a knob changed it
    std::function<void()> onRevert;                         // "Revert to default"
    std::function<void()> onOpenPlugin;                     // the window of a plugin instrument
    std::function<void()> onPin;                            // "Dock bottom" / "Undock"
    std::function<void()> onClose;                          // the x of the pinned panel
    std::function<int()> trackIndex;                        // of the highlighted track (-1: none)
    bool pinned = false;
    int lane = -1;   // >= 1: the sound of this take lane (`track` then hands out a stand-in carrying the lane's values)

    SoundPanel()
    {
        buildGroups();
        revert.setTooltip("Back to the instrument's own sound: envelope, tone, LFO, oscillators and volume reset; effects stay (Ctrl+Z undoes it)");
        revert.onClick = [this] { if (onRevert) onRevert(); };
        pin.onClick = [this] { if (onPin) onPin(); };
        openPlugin.onClick = [this] { if (onOpenPlugin) onOpenPlugin(); };
        openPlugin.setWantsKeyboardFocus(false);
        openPlugin.setMouseClickGrabsKeyboardFocus(false);
        addChildComponent(openPlugin);
        for (auto* b : { &revert, &pin })
        {
            b->setWantsKeyboardFocus(false);
            b->setMouseClickGrabsKeyboardFocus(false);
            addAndMakeVisible(b);
        }
        close.setButtonText(juce::String::charToString(0x00d7));
        close.setTooltip("Close");
        close.setWantsKeyboardFocus(false);
        close.setMouseClickGrabsKeyboardFocus(false);
        close.onClick = [this] { if (onClose) onClose(); };
        addChildComponent(close);
        for (auto& k : knobs)
        {
            auto& s = k->slider;
            s.setSliderStyle(juce::Slider::LinearHorizontal);
            s.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            s.setRange(0.0, 1.0);
            s.setLookAndFeel(&look);
            s.setWantsKeyboardFocus(false);
            s.setMouseClickGrabsKeyboardFocus(false);
            auto* knob = k.get();
            s.onValueChange = [this, knob]
            {
                if (auto* t = track ? track() : nullptr)
                {
                    knob->set(*t, (float) knob->slider.getValue());
                    edited("knob " + knob->group + " " + knob->name);
                }
            };
            addAndMakeVisible(s);
        }
        addAndMakeVisible(curve);
        addAndMakeVisible(pad);
    }

    // The effect chain at the right (owned by the caller).
    void setChain(EffectsPanel& c)
    {
        chain = &c;
        chainView.setViewedComponent(&c, false);
        chainView.setScrollBarsShown(true, false);
        chainView.setScrollBarThickness(8);
        chainView.setWantsKeyboardFocus(false);
        addAndMakeVisible(chainView);
        chainView.toBack();   // its top reaches up beside the buttons: they stay in front, so that all of each can be clicked
        refresh();
        resized();
    }

    ~SoundPanel() override
    {
        for (auto& k : knobs)
            k->slider.setLookAndFeel(nullptr);
    }

    // Shows the track's values; knobs that do nothing for it are greyed out.
    void refresh()
    {
        auto* t = track ? track() : nullptr;
        revert.setEnabled(t != nullptr);
        pin.setButtonText(pinned ? "Undock" : "Dock bottom");
        revert.setButtonText(lane >= 1 ? "Follow track" : "Revert to default");
        close.setVisible(pinned);
        for (auto* b : { &revert, &pin, &close })
            colour(*b, Palette::control);
        if (chain != nullptr)
        {
            chain->track = trackIndex ? trackIndex() : -1;
            chain->lane = lane >= 1 ? lane : -1;
            fitChain();
        }
        bool changed = false;
        if (t != nullptr && (int) t->instrument != extrasFor)
        {
            extrasFor = (int) t->instrument;
            showExtras(*t);
            changed = true;
        }
        // A plugin instrument has its own controls: only the volume stays here, with a way to the plugin's window.
        const bool isPlugin = t != nullptr && t->instrument == Instrument::vst;
        const juce::String name = isPlugin ? juce::String(t->vstName) : juce::String();
        colour(openPlugin, Palette::accentOn);
        if (isPlugin != pluginTrack || name != pluginName)
        {
            pluginTrack = isPlugin;
            pluginName = name;
            for (auto& k : knobs)
                k->slider.setVisible(! isPlugin ? k->extra < extraCount : k->group == "OUTPUT");
            curve.setVisible(! isPlugin);
            pad.setVisible(! isPlugin);
            revert.setVisible(! isPlugin);
            openPlugin.setVisible(isPlugin);
            resized();
            changed = true;
        }
        for (auto& k : knobs)
        {
            // A lane has its own envelope, tone and volume (and effects); everything else comes from the track.
            const bool laneHasIt = lane < 1 || k->group == "AMP ENVELOPE" || k->group == "OUTPUT" || (k->group == "FILTER" && k->name != "Glide");
            const bool on = t != nullptr && laneHasIt && k->works(*t);
            if (on != k->slider.isEnabled())
            {
                k->slider.setEnabled(on);
                changed = true;
            }
            if (t != nullptr)
            {
                k->slider.setDoubleClickReturnValue(true, k->standard(*t));
                if (! k->slider.isMouseButtonDown())
                {
                    const double before = k->slider.getValue();
                    k->slider.setValue(k->get(*t), juce::dontSendNotification);
                    changed = changed || before != k->slider.getValue();   // (its value is written below it)
                }
            }
        }
        juce::String now;
        if (t != nullptr)
        {
            const auto e = envOf(*t);
            now = juce::String(t->name) + "/" + juce::String((int) t->instrument) + "/" + juce::String(e.attack) + "/" + juce::String(e.decay)
                  + "/" + juce::String(e.sustain) + "/" + juce::String(e.release);
            for (const auto& fx : t->effects)
                now << "/" << (int) fx.type << (fx.bypass ? "-" : "+") << fx.p[0] << "," << fx.p[1] << "," << fx.p[2] << fx.vstName;
        }
        if (changed || now != shown)
        {
            if (changed)
                resized();
            shown = now;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::card);
        g.setColour(Palette::accent.withAlpha(0.7f));
        if (pinned)
            g.drawHorizontalLine(0, 0.0f, (float) getWidth());
        else
            g.drawRect(getLocalBounds(), 2);
        const auto* t = track ? track() : nullptr;
        g.setColour(Palette::dim);
        g.setFont(Palette::fs(11.5f));
        g.drawText(lane >= 1 ? "Lane " + juce::String(lane + 1) : juce::String("Instrument"), 10, headerH - 12, 120, 14, juce::Justification::left);
        g.setColour(Palette::control);
        g.fillRect(divider, 8, 1, getHeight() - 16);
        if (pluginTrack)   // one box in the place of all the others: the plugin's name, its window and the volume
        {
            const auto r = pluginBox.toFloat().reduced(3.0f);
            g.setColour(Palette::bg.withAlpha(0.55f));
            g.fillRoundedRectangle(r, 7.0f);
            g.setColour(Palette::control.withAlpha(0.8f));
            g.fillRoundedRectangle(r.withHeight(20.0f), 7.0f);
            g.setColour(Palette::text);
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(11.5f), juce::Font::bold)));
            g.drawText(pluginName.toUpperCase(), r.withHeight(20.0f).toNearestInt(), juce::Justification::centred);
            g.setColour(Palette::dim);
            g.setFont(Palette::fs(13.0f));
            g.drawText("This plugin has its own sound controls.", pluginBox.getX(), pluginBox.getY() + 42, pluginBox.getWidth(), 20, juce::Justification::centred);
            g.setColour(Palette::control);
            g.fillRect(pluginBox.getCentreX() - 170, pluginBox.getY() + 130, 340, 1);
        }
        for (const auto& group : groups)
        {
            if (pluginTrack)
                break;
            if (group.title == extraTitle && extraCount == 0)
                continue;
            const auto r = group.area.toFloat().reduced(3.0f);
            g.setColour(Palette::bg.withAlpha(0.55f));
            g.fillRoundedRectangle(r, 7.0f);
            g.setColour(Palette::control.withAlpha(0.8f));
            g.fillRoundedRectangle(r.withHeight(20.0f), 7.0f);
            g.setColour(Palette::text);
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(11.5f), juce::Font::bold)));
            auto title = group.title;
            if (title == extraTitle && t != nullptr)
                title = juce::String(instrumentLabel(t->instrument)).toUpperCase();
            if (title == "FILTER" && t != nullptr && t->instrument != Instrument::synth)
                title = "TONE";
            g.drawText(title, r.withHeight(20.0f).toNearestInt(), juce::Justification::centred);
        }
        for (auto& k : knobs)
        {
            if (! k->slider.isVisible())
                continue;
            const float alpha = k->slider.isEnabled() ? 1.0f : 0.35f;
            g.setColour(Palette::dim.withMultipliedAlpha(alpha));
            g.setFont(Palette::fs(11.5f));
            const auto b = k->slider.getBounds();
            auto label = k->name;
            if (t != nullptr && t->instrument != Instrument::synth && k->group == "FILTER")
                label = k->name == "Cutoff" ? "Tone" : k->name == "Resonance" ? "Decay" : k->name;
            g.drawText(label, b.getX() - labelW, b.getY(), labelW - 4, b.getHeight(), juce::Justification::centredLeft);
            if (t != nullptr && k->slider.isEnabled())
            {
                const auto v = (float) k->slider.getValue();
                g.setColour(Palette::text);
                g.drawText(k->text ? k->text(v) : juce::String(juce::roundToInt(v * 100.0f)) + " %", b.getRight() + 2, b.getY(), valueW - 2, b.getHeight(), juce::Justification::centredRight);
            }
        }
    }

    void resized() override
    {
        close.setBounds(getWidth() - 30, 6, 24, 22);
        pin.setBounds(getWidth() - 140, 6, 104, 22);
        // The instrument part keeps its place and size at the left (narrower only in a narrow window); the chain gets the rest.
        const float scale = juce::jlimit(0.6f, 1.0f, (float) (getWidth() - minChainW) / (float) instrumentW);
        const int width = juce::roundToInt(scale * (float) instrumentW);
        revert.setBounds(8 + width - 124, 6, 124, 22);
        divider = 8 + width + 8;
        if (chain != nullptr)
        {
            chainView.setBounds(divider + 2, headerH - 15, getWidth() - divider - 6, height - headerH + 11);
            fitChain();
        }
        if (pluginTrack)
        {
            pluginBox = { 8, headerH, width, 2 * 30 + 7 * lineH };   // as much room as the boxes of a built-in instrument take
            openPlugin.setBounds(pluginBox.getCentreX() - 80, pluginBox.getY() + 76, 160, 32);
            const int rowW = 340;
            for (auto& group : groups)
                if (group.title == "OUTPUT")
                    knobs[(size_t) group.first]->slider.setBounds(pluginBox.getCentreX() - rowW / 2 + labelW, pluginBox.getY() + 150, rowW - labelW - valueW, lineH);
            return;
        }
        // Two rows of boxes, each a list of bars; the envelope and tone boxes also hold their graphic.
        int y = headerH;
        for (int row = 0; row < 2; ++row)
        {
            int total = 0;
            for (const auto& group : groups)
                if (group.row == row && shownGroup(group))
                {
                    total += boxW + group.extra;
                }
            const float stretch = (float) width / (float) juce::jmax(1, total);   // both rows end at the same place
            float x = 8.0f;
            // Five settings of an instrument sit a little closer, so that the view does not grow for them.
            const int extraStep = extraCount > 4 ? 18 : lineH;
            int h = 30;
            for (const auto& group : groups)
                if (group.row == row && shownGroup(group))
                    h = juce::jmax(h, 30 + (group.title == extraTitle ? extraCount * extraStep : group.count * lineH));
            for (auto& group : groups)
            {
                if (group.row != row)
                    continue;
                if (! shownGroup(group))
                {
                    group.area = {};
                    continue;
                }
                const float w = stretch * (float) (boxW + group.extra);
                group.area = { juce::roundToInt(x), y, juce::roundToInt(x + w) - juce::roundToInt(x), h };
                const int listW = group.extra > 0 ? juce::roundToInt(w * (float) boxW / (float) (boxW + group.extra)) : group.area.getWidth();
                const int step = group.title == extraTitle ? extraStep : lineH;
                for (int i = 0; i < group.count; ++i)
                    knobs[(size_t) (group.first + i)]->slider.setBounds(group.area.getX() + 10 + labelW, y + 26 + i * step,
                                                                        juce::jmax(20, listW - 20 - labelW - valueW), step);
                const auto spare = juce::Rectangle<int>(group.area.getX() + listW, y + 25, group.area.getWidth() - listW - 9, h - 31);
                if (group.title == "AMP ENVELOPE")
                    curve.setBounds(spare);
                else if (group.title == "FILTER")
                    pad.setBounds(spare);
                x += w;
            }
            y += h;
        }
    }

private:
    // The bar of the effect chain's cards: it fills up to the value (from the middle for one with a plus and a minus side).
    struct BarLook : juce::LookAndFeel_V4
    {
        int getSliderThumbRadius(juce::Slider&) override { return 0; }
        void drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider& s) override
        {
            const float alpha = s.isEnabled() ? 1.0f : 0.35f;
            const juce::Rectangle<float> bar((float) x, (float) y + (float) h * 0.5f - 4.0f, (float) w, 8.0f);
            g.setColour(Palette::control.withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(bar, 3.0f);
            const float from = s.getProperties()["centred"] ? bar.getCentreX() : bar.getX();
            g.setColour(Palette::accent.withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(bar.withLeft(juce::jmin(pos, from)).withRight(juce::jmax(pos, from)), 3.0f);
        }
    };

    // The envelope as a curve with a point to drag for each of its values.
    struct Curve : juce::Component
    {
        explicit Curve(SoundPanel& o) : owner(o) { setMouseClickGrabsKeyboardFocus(false); }

        static constexpr float hold = 0.5f;
        juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced(7.0f); }
        float unit() const { return area().getWidth() / (3.0f * 1.06f + hold); }   // fixed, so a point stays under the mouse
        // The ends of attack, decay, the held part and release.
        std::array<juce::Point<float>, 4> points(const Env& e) const
        {
            const auto r = area();
            const float u = unit(), level = r.getBottom() - r.getHeight() * juce::jlimit(0.0f, 1.0f, e.sustain);
            const float a = r.getX() + (0.06f + timeToKnob(e.attack)) * u, d = a + (0.06f + timeToKnob(e.decay)) * u,
                        s = d + hold * u, rel = s + (0.06f + timeToKnob(e.release)) * u;
            return { juce::Point<float>(a, r.getY()), { d, level }, { s, level }, { rel, r.getBottom() } };
        }
        Track* target() const
        {
            auto* t = owner.track ? owner.track() : nullptr;
            return t != nullptr && enveloped(*t) ? t : nullptr;
        }
        int handleAt(juce::Point<float> p) const
        {
            int best = -1;
            if (const auto* t = target())
            {
                const auto pts = points(envOf(*t));
                float near = 14.0f;
                for (int i = 0; i < 4; ++i)
                    if (pts[(size_t) i].getDistanceFrom(p) <= near)
                    {
                        near = pts[(size_t) i].getDistanceFrom(p);
                        best = i;
                    }
            }
            return best;
        }

        void paint(juce::Graphics& g) override
        {
            const auto* t = target();
            if (t == nullptr)
                return;
            const auto e = envOf(*t);
            const auto r = area();
            const auto p = points(e);
            juce::Path line;
            line.startNewSubPath(r.getX(), r.getBottom());
            line.lineTo(p[0]);
            line.quadraticTo(p[0].x + (p[1].x - p[0].x) * 0.25f, p[1].y, p[1].x, p[1].y);
            line.lineTo(p[2]);
            line.quadraticTo(p[2].x + (p[3].x - p[2].x) * 0.25f, p[3].y, p[3].x, p[3].y);
            juce::Path filled(line);
            filled.closeSubPath();
            g.setColour(Palette::accent.withAlpha(0.18f));
            g.fillPath(filled);
            g.setColour(Palette::accent);
            g.strokePath(line, juce::PathStrokeType(2.0f));
            for (int i = 0; i < 4; ++i)
            {
                const float rad = i == (dragging >= 0 ? dragging : hover) ? 6.0f : 4.5f;
                g.setColour(Palette::text);
                g.fillEllipse(juce::Rectangle<float>(rad * 2.0f, rad * 2.0f).withCentre(p[(size_t) i]));
            }
        }

        void mouseMove(const juce::MouseEvent& e) override { setHover(handleAt(e.position)); }
        void mouseExit(const juce::MouseEvent&) override { setHover(-1); }
        void setHover(int h)
        {
            if (h == hover)
                return;
            hover = h;
            setMouseCursor(h < 0 ? juce::MouseCursor::NormalCursor : juce::MouseCursor::DraggingHandCursor);
            repaint();
        }
        void mouseDown(const juce::MouseEvent& e) override
        {
            dragging = handleAt(e.position);
            if (const auto* t = target())
                start = envOf(*t);
        }
        void mouseUp(const juce::MouseEvent&) override { dragging = -1; repaint(); }
        void mouseDrag(const juce::MouseEvent& e) override
        {
            auto* t = target();
            if (t == nullptr || dragging < 0)
                return;
            const float dx = (float) e.getDistanceFromDragStartX() / unit(), dy = (float) e.getDistanceFromDragStartY() / area().getHeight();
            const auto moved = [dx](float seconds) { return knobToTime(juce::jlimit(0.0f, 1.0f, timeToKnob(seconds) + dx)); };
            Env env = start;
            env.custom = true;
            if (dragging == 0) env.attack = moved(start.attack);
            if (dragging == 1) env.decay = moved(start.decay);
            if (dragging == 3) env.release = moved(start.release);
            if (dragging == 1 || dragging == 2) env.sustain = juce::jlimit(0.0f, 1.0f, start.sustain - dy);
            t->env = env;
            owner.edited("envelope point " + juce::String(dragging));
        }

        SoundPanel& owner;
        Env start;
        int hover = -1, dragging = -1;
    };

    // Cutoff (left to right) and resonance (bottom to top) with one drag.
    struct Pad : juce::Component
    {
        explicit Pad(SoundPanel& o) : owner(o)
        {
            setMouseClickGrabsKeyboardFocus(false);
            setMouseCursor(juce::MouseCursor::CrosshairCursor);
        }
        juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced(6.0f); }
        Track* target() const
        {
            auto* t = owner.track ? owner.track() : nullptr;
            return t != nullptr && builtIn(*t) ? t : nullptr;
        }
        void paint(juce::Graphics& g) override
        {
            g.setColour(Palette::control.withAlpha(0.45f));
            g.fillRoundedRectangle(getLocalBounds().toFloat(), 6.0f);
            const auto* t = target();
            if (t == nullptr)
                return;
            const bool synth = t->instrument == Instrument::synth;
            const auto r = area();
            const float x = r.getX() + r.getWidth() * t->cutoff, y = r.getBottom() - r.getHeight() * t->resonance;
            g.setColour(Palette::dim);
            g.setFont(Palette::fs(10.5f));
            g.drawText(synth ? "Resonance ^" : "Decay ^", r.toNearestInt(), juce::Justification::topLeft);
            g.drawText(synth ? "Cutoff >" : "Tone >", r.toNearestInt(), juce::Justification::bottomRight);
            g.setColour(Palette::accent.withAlpha(0.45f));
            g.drawVerticalLine(juce::roundToInt(x), r.getY(), r.getBottom());
            g.drawHorizontalLine(juce::roundToInt(y), r.getX(), r.getRight());
            g.setColour(Palette::accent);
            g.fillEllipse(juce::Rectangle<float>(13.0f, 13.0f).withCentre({ x, y }));
        }
        void set(float cutoff, float resonance)
        {
            if (auto* t = target())
            {
                t->cutoff = juce::jlimit(0.0f, 1.0f, cutoff);
                t->resonance = juce::jlimit(0.0f, 1.0f, resonance);
                owner.edited("tone pad");
            }
        }
        void mouseDown(const juce::MouseEvent& e) override { mouseDrag(e); }
        void mouseDrag(const juce::MouseEvent& e) override
        {
            const auto r = area();
            set((e.position.x - r.getX()) / r.getWidth(), (r.getBottom() - e.position.y) / r.getHeight());
        }
        void mouseDoubleClick(const juce::MouseEvent&) override { set(Track().cutoff, Track().resonance); }

        SoundPanel& owner;
    };

    struct Knob
    {
        juce::String group, name;
        std::function<float(const Track&)> get, standard;
        std::function<void(Track&, float)> set;
        std::function<bool(const Track&)> works;
        std::function<juce::String(float)> text;
        juce::Slider slider;
        int extra = -1;   // >= 0: the instrument's own setting with this number (shown only if it has that many)
    };
    struct Group
    {
        juce::String title;
        int row, first, count;
        juce::Rectangle<int> area;
        int extra = 0;   // more width, for a graphic
    };

    static constexpr const char* extraTitle = "SPECIAL";
    bool shownGroup(const Group& g) const { return g.title != extraTitle || extraCount > 0; }

    // Names the instrument's own knobs after it and shows as many as it has.
    void showExtras(const Track& t)
    {
        engine::extras::Spec specs[numSoundExtras] {};
        extraCount = engine::extras::of(t.instrument, specs);
        for (auto& k : knobs)
        {
            if (k->extra < 0)
                continue;
            if (k->extra < extraCount)
            {
                const auto spec = specs[k->extra];
                k->name = spec.name;
                k->text = nullptr;
                if (spec.hz != nullptr)
                    k->text = [hz = spec.hz](float v)
                    {
                        const float f = hz(v);
                        return f >= 1000.0f ? juce::String(f / 1000.0f, 1) + " kHz" : juce::String(f, f < 10.0f ? 2 : 0) + " Hz";
                    };
            }
            k->slider.setVisible(k->extra < extraCount && t.instrument != Instrument::vst);
        }
    }

    static bool builtIn(const Track& t)  { return t.instrument != Instrument::vst; }
    static bool pitched(const Track& t)  { return builtIn(t) && t.instrument != Instrument::drums; }
    static bool enveloped(const Track& t) { return instrumentHasEnvelope(t.instrument); }
    // A plucked string keeps the pitch it was struck with: no glide or pitch LFO.
    static bool bends(const Track& t)
    {
        return pitched(t) && t.instrument != Instrument::pluck && t.instrument != Instrument::harp && t.instrument != Instrument::pluckBass;
    }
    static float timeToKnob(float seconds) { return juce::jlimit(0.0f, 1.0f, std::log(juce::jmax(0.001f, seconds) / 0.001f) / std::log(8000.0f)); }
    static float knobToTime(float v)       { return 0.001f * std::pow(8000.0f, v); }
    static Env envOf(const Track& t)       { return t.env.custom ? t.env : instrumentDefaultEnv(t.instrument, t.resonance); }

    void group(const juce::String& title, int row)
    {
        Group g;
        g.title = title;
        g.row = row;
        g.first = (int) knobs.size();
        g.count = 0;
        groups.push_back(std::move(g));
    }
    Knob& add(const juce::String& name)
    {
        knobs.push_back(std::make_unique<Knob>());
        ++groups.back().count;
        auto& k = *knobs.back();
        k.group = groups.back().title;
        k.name = name;
        return k;
    }

    void envKnob(const juce::String& name, float Env::*member, bool isTime)
    {
        auto& k = add(name);
        k.works = enveloped;
        k.get = [member, isTime](const Track& t) { const float v = envOf(t).*member; return isTime ? timeToKnob(v) : v; };
        k.standard = [member, isTime](const Track& t) { const float v = instrumentDefaultEnv(t.instrument, t.resonance).*member; return isTime ? timeToKnob(v) : v; };
        k.set = [member, isTime](Track& t, float v)
        {
            Env e = envOf(t);
            e.custom = true;
            e.*member = isTime ? knobToTime(v) : v;
            t.env = e;
        };
        if (isTime)
            k.text = [](float v)
            {
                const float s = knobToTime(v);
                return s < 1.0f ? juce::String(juce::roundToInt(s * 1000.0f)) + " ms" : juce::String(s, 2) + " s";
            };
    }

    void patchKnob(const juce::String& name, float SoundPatch::*member, bool (*works)(const Track&) = pitched)
    {
        auto& k = add(name);
        k.works = works;
        k.get = [member](const Track& t) { return t.patch.*member; };
        k.standard = [member](const Track&) { return SoundPatch().*member; };
        k.set = [member](Track& t, float v) { t.patch.*member = v; };
    }

    // The chain is as high as its rows of cards; a new effect is scrolled into view.
    void fitChain()
    {
        const int cards = juce::jmin(chain->numEffects() + 1, maxEffects);
        int w = chainView.getWidth();
        if (w <= 0)
            return;
        if (EffectsPanel::sizeFor(cards, w).y > chainView.getHeight())
            w -= chainView.getScrollBarThickness();
        chain->setSize(w, juce::jmax(chainView.getHeight(), EffectsPanel::sizeFor(cards, w).y));
        if (chain->numEffects() > shownEffects && shownTrack == chain->track)
            chainView.setViewPosition(0, chain->getHeight());
        shownEffects = chain->numEffects();
        shownTrack = chain->track;
    }

    // A bar, a point of the curve or the pad changed the track.
    void edited(const juce::String& key)
    {
        if (onEdit)
            onEdit(key);
        refresh();
        curve.repaint();
        pad.repaint();
        repaint();
    }

    static void colour(juce::TextButton& b, juce::Colour fill)
    {
        b.setColour(juce::TextButton::buttonColourId, fill);
        b.setColour(juce::TextButton::textColourOffId, Palette::text);
    }

    void buildGroups()
    {
        group("AMP ENVELOPE", 0);
        envKnob("Attack", &Env::attack, true);
        envKnob("Decay", &Env::decay, true);
        envKnob("Sustain", &Env::sustain, false);
        envKnob("Release", &Env::release, true);
        groups.back().extra = 130;   // room for the envelope as a curve

        group("FILTER", 0);
        for (const bool cutoff : { true, false })
        {
            auto& k = add(cutoff ? "Cutoff" : "Resonance");
            float Track::*member = cutoff ? &Track::cutoff : &Track::resonance;
            k.works = builtIn;
            k.get = [member](const Track& t) { return t.*member; };
            k.standard = [member](const Track&) { return Track().*member; };
            k.set = [member](Track& t, float v) { t.*member = v; };
        }
        patchKnob("Glide", &SoundPatch::glide, bends);
        groups.back().extra = 100;   // room for the pad

        group("PITCH LFO", 0);
        patchKnob("Delay", &SoundPatch::lfoDelay, bends);
        patchKnob("Freq", &SoundPatch::lfoFreq, bends);
        patchKnob("Amount", &SoundPatch::lfoAmt, bends);

        group("OSCILLATOR 2", 1);
        patchKnob("Level", &SoundPatch::osc2Level);
        patchKnob("Pitch", &SoundPatch::osc2Pitch);
        knobs.back()->slider.getProperties().set("centred", true);
        knobs.back()->text = [](float v) { const int n = juce::roundToInt((v - 0.5f) * 48.0f); return (n > 0 ? "+" : "") + juce::String(n) + " st"; };
        patchKnob("Fine", &SoundPatch::osc2Detune);
        knobs.back()->slider.getProperties().set("centred", true);
        knobs.back()->text = [](float v) { const int n = juce::roundToInt((v - 0.5f) * 100.0f); return (n > 0 ? "+" : "") + juce::String(n) + " cents"; };

        group("UNISON", 1);
        patchKnob("Detune", &SoundPatch::detune);
        patchKnob("Spread", &SoundPatch::spread);

        group(extraTitle, 1);
        for (int i = 0; i < numSoundExtras; ++i)
        {
            auto& k = add("Special " + juce::String(i + 1));
            k.extra = i;
            k.works = builtIn;
            k.get = [i](const Track& t) { return engine::extras::value(t, i); };
            k.standard = [i](const Track& t)
            {
                engine::extras::Spec specs[numSoundExtras] {};
                return i < engine::extras::of(t.instrument, specs) ? specs[i].standard : 0.0f;
            };
            k.set = [i](Track& t, float v) { engine::extras::set(t, i, v); };
        }

        group("OUTPUT", 1);
        auto& volume = add("Volume");
        volume.works = [](const Track&) { return true; };
        volume.get = [](const Track& t) { return gainToFader(t.volume); };
        volume.standard = [this](const Track&) { return gainToFader(lane >= 1 ? 1.0f : Track().volume); };
        volume.text = [](float v)
        {
            const float gain = faderToGain(v);
            return gain < 0.001f ? juce::String("-inf") : (gain > 1.005f ? "+" : "") + juce::String(20.0f * std::log10(gain), 1) + " dB";
        };
        volume.set = [](Track& t, float v) { t.volume = faderToGain(v); };
    }

    BarLook look;
    static constexpr int headerH = 34, boxW = 204, lineH = 21, labelW = 58, valueW = 66;
    static constexpr int instrumentW = 3 * boxW + 130 + 100, minChainW = 430;
    int divider = 0;
    bool pluginTrack = false;
    int extraCount = 0, extrasFor = -1;
    juce::Rectangle<int> pluginBox;
    juce::String pluginName;
    juce::TextButton openPlugin { "Open plugin" };
    Curve curve { *this };
    Pad pad { *this };
    EffectsPanel* chain = nullptr;
    juce::Viewport chainView;
    int shownEffects = 0, shownTrack = -1;
    juce::TextButton revert { "Revert to default" }, pin { "Dock bottom" }, close;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<Group> groups;
    juce::String shown;
};
