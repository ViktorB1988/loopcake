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
#include "EqCurve.h"
#include "DockButton.h"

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
    std::function<void()> onPinSide;                        // "Dock right" / "Undock"
    std::function<void(int width)> onResize;                // dragged at its left edge (docked right)
    std::function<void()> onClose;                          // the x of the pinned panel
    std::function<int()> trackIndex;                        // of the highlighted track (-1: none)
    bool pinned = false;
    bool side = false;   // docked at the right: a column, everything stacked (the window scrolls it)
    bool floating = false;   // that column in a window of its own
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
        pinSide.onClick = [this] { if (onPinSide) onPinSide(); };
        for (auto* b : std::initializer_list<juce::TextButton*> { &revert, &pin, &pinSide })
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
        // (the equalizer belongs to the whole track, not to a take lane)
        eqCurve.track = [this] { return lane >= 1 || ! track ? nullptr : track(); };
        eqCurve.onEdit = [this](const juce::String& key) { edited(key); };
        addAndMakeVisible(eqCurve);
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
        pin.set(pinned && ! side ? DockButton::Icon::undock : DockButton::Icon::bottom);
        pinSide.set(pinned && side && ! floating ? DockButton::Icon::undock : DockButton::Icon::right);
        for (auto& k : knobs)
            k->slider.setScrollWheelEnabled(! side);   // (there the wheel scrolls the column)
        const juce::String revertText = lane >= 1 ? "Follow track" : side ? "Revert" : "Revert to default";
        const bool renamed = revertText != revert.getButtonText();   // (in the column its width follows its words)
        revert.setButtonText(revertText);
        close.setVisible(pinned);
        for (auto* b : std::initializer_list<juce::TextButton*> { &revert, &pin, &pinSide, &close })
            colour(*b, Palette::control);
        if (chain != nullptr)
        {
            chain->track = trackIndex ? trackIndex() : -1;
            chain->lane = lane >= 1 ? lane : -1;
            if (! side)
                fitChain();
        }
        bool changed = side && renamed;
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
        // Without an envelope (drums, piano) its block is left out, and the drums' Tone and Decay get no picture.
        if (! isPlugin && t != nullptr)
        {
            curve.setVisible(enveloped(*t));
            pad.setVisible(t->instrument != Instrument::drums);
            const bool drums = t->instrument == Instrument::drums;
            for (auto& k : knobs)
            {
                if (k->group == "AMP ENVELOPE")
                    k->slider.setVisible(enveloped(*t));
                else if (k->group == "PITCH LFO" || k->group == "OSCILLATOR 2" || k->group == "UNISON" || k->name == "Glide")
                    k->slider.setVisible(! drums);   // (they do nothing to drums)
            }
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
            now << "/eq" << (int) t->eq.on;
            for (int b = 0; b < Eq::bands; ++b)
                now << "," << t->eq.freq[b] << "," << t->eq.gain[b];
            for (const auto& fx : t->effects)
                now << "/" << (int) fx.type << (fx.bypass ? "-" : "+") << fx.p[0] << "," << fx.p[1] << "," << fx.p[2] << fx.vstName;
        }
        if (changed || now != shown)
        {
            if (changed)
                resized();
            shown = now;
            eqCurve.repaint();
            if (! side && chain != nullptr)
                fitChain();   // (an effect more or less: the chain may need other room)
            repaint();
        }
        if (side)
            fitSide(false);
    }

    // Docked right: as high as its content, at least as high as the space it has.
    // It leaves room for the scroll bar only while there is one. `relayout`: lay out even if the size stays.
    void fitSide(bool relayout)
    {
        const auto* view = findParentComponentOfClass<juce::Viewport>();
        if (view == nullptr || view->getWidth() <= 0)
            return;
        int width = view->getWidth();
        if (sideHeight(width) > view->getHeight())
            width -= view->getScrollBarThickness();
        const int h = juce::jmax(sideHeight(width), view->getHeight());
        if (width != getWidth() || h != getHeight())
            setSize(width, h);   // (lays out)
        else if (relayout || (chain != nullptr && chainView.getHeight() != chain->heightFor(width - 12)))
            resized();   // (the latter: an effect was added or removed while the view as a whole stayed as high)
    }

    int sideHeight(int width) const
    {
        std::vector<juce::Rectangle<int>> boxes;
        int h = sideBoxes(width, boxes) + sideEqH;
        if (chain != nullptr)
            h += 4 + chain->heightFor(width - 12) + 6;
        return h;
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        setMouseCursor(side && e.x < 8 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto* view = findParentComponentOfClass<juce::Viewport>();
        resizeFrom = side && e.x < 8 && view != nullptr ? view->getWidth() + 2 : 0;   // the column: the view and its frame
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (resizeFrom > 0 && onResize)
            onResize(resizeFrom - (e.getScreenX() - e.getMouseDownScreenX()));
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(side ? Palette::rowWhite : Palette::card);   // docked right: as the instrument list above it
        g.setColour(Palette::accent.withAlpha(0.7f));
        if (side)
        {
            if (chain != nullptr)   // as quiet as the line under the instrument list's search field
            {
                g.setColour(Palette::panelEdge.withAlpha(0.6f));
                g.fillRect(1, chainView.getY() - 4, getWidth() - 2, 1);
            }
        }
        else if (pinned)
            g.drawHorizontalLine(0, 0.0f, (float) getWidth());
        else
            g.drawRect(getLocalBounds(), 2);
        const auto* t = track ? track() : nullptr;
        // The name of the instrument heads the view (of a lane: with its number).
        juce::String heading ("Sound settings");
        if (t != nullptr)
            heading = t->instrument == Instrument::vst ? juce::String(t->vstName) : juce::String(instrumentLabel(t->instrument));
        if (lane >= 1)
            heading = "Lane " + juce::String(lane + 1) + ":  " + heading;
        g.setColour(Palette::text);
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(13.0f), juce::Font::bold)));
        g.drawText(heading, 10, side ? 12 : headerH - 15, juce::jmax(0, revert.isVisible() ? revert.getX() - 14 : getWidth() - 110), 18, juce::Justification::left);
        g.setColour(Palette::control);
        if (! side)
            g.fillRect(divider, 8, 1, getHeight() - 16);
        if (pluginTrack)   // one box in the place of all the others: the plugin's name, its window and the volume
        {
            const auto r = pluginBox.toFloat().reduced(3.0f);
            g.setColour(Palette::dim);
            g.setFont(Palette::fs(13.0f));
            g.drawText("This plugin has its own sound controls.", pluginBox.getX(), pluginBox.getY() + 42, pluginBox.getWidth(), 20, juce::Justification::centred);
            g.setColour(Palette::control);
            const int ruleW = juce::jmin(340, pluginBox.getWidth() - 20);
            g.fillRect(pluginBox.getCentreX() - ruleW / 2, pluginBox.getY() + 130, ruleW, 1);
        }
        for (const auto& group : groups)
        {
            if (pluginTrack)
                break;
            if (group.title == extraTitle && extraCount == 0)
                continue;
            const auto r = group.area.toFloat().reduced(3.0f);
            const float titleH = side ? (float) sideTitleH : 20.0f;
            auto title = group.title;
            if (title == "FILTER" && t != nullptr && t->instrument != Instrument::synth)
                title = "TONE";
            title = title.substring(0, 1) + title.substring(1).toLowerCase().replace("lfo", "LFO");
            if (group.title == extraTitle && t != nullptr)
                title = instrumentLabel(t->instrument);
            g.setColour(Palette::dim);   // a small quiet label: the settings below are what counts
            g.setFont(Palette::fs(11.0f));
            g.drawText(title, r.withHeight(titleH).toNearestInt().withTrimmedLeft(side ? 5 : 7).translated(0, side ? 5 : 0), juce::Justification::centredLeft);
            // A thin line sets each block of settings off from the one above it (and, side by side, from the one beside it).
            g.setColour(Palette::panelEdge.withAlpha(0.55f));
            if (side ? group.area.getY() > sideTop : group.row > 0)
                g.fillRect(group.area.getX() + 6, group.area.getY() + (side ? 2 : 0), group.area.getWidth() - 12, 1);
        }
        if (side && ! pluginTrack && getWidth() >= twoColumnsFrom)
        {
            int end = sideTop;
            for (const auto& group : groups)
                end = juce::jmax(end, group.area.getBottom());
            g.setColour(Palette::panelEdge.withAlpha(0.55f));
            g.fillRect(6 + (getWidth() - 12) / 2, sideTop + 8, 1, end - sideTop - 14);
        }
        for (auto& k : knobs)
        {
            if (! k->slider.isVisible())
                continue;
            // A setting that does nothing as it stands is paler, so that what shapes the sound shows at a glance.
            const bool none = (float) k->slider.getValue() < 0.005f;
            const bool idle = t != nullptr && (k->group == "OSCILLATOR 2" ? t->patch.osc2Level < 0.005f
                                               : none && (k->group == "UNISON" || k->name == "Glide" || (k->group == "PITCH LFO" && k->name != "Freq")));
            const float alpha = ! k->slider.isEnabled() ? 0.35f : idle ? 0.5f : 1.0f;
            g.setColour(Palette::dim.withMultipliedAlpha(alpha));
            g.setFont(Palette::fs(11.5f));
            const auto b = k->slider.getBounds();
            auto label = k->name;
            if (t != nullptr && t->instrument != Instrument::synth && k->group == "FILTER")
                label = k->name == "Cutoff" ? "Tone" : k->name == "Resonance" ? "Decay" : k->name;
            g.drawText(label, b.getX() - labelWidth(), b.getY(), labelWidth() - 4, b.getHeight(), juce::Justification::centredLeft);
            if (t != nullptr && k->slider.isEnabled())
            {
                const auto v = (float) k->slider.getValue();
                g.setColour(idle ? Palette::dim.withMultipliedAlpha(alpha) : Palette::text);
                g.drawText(k->text ? k->text(v) : juce::String(juce::roundToInt(v * 100.0f)) + " %", b.getRight() + 2, b.getY(), valueWidth() - 2, b.getHeight(), juce::Justification::centredRight);
            }
        }
    }

    void resized() override
    {
        close.setBounds(getWidth() - 30, 6, 24, 22);
        if (side)   // the same button, at the same distance from the edge, as the instrument list's above it
            close.setBounds(sideRight() - 28, 10, 28, 22);
        if (side)
        {
            resizedSide();
            return;
        }
        pin.setBounds(getWidth() - 64, 6, 28, 22);
        pinSide.setBounds(getWidth() - 96, 6, 28, 22);
        // The instrument part keeps its place and size at the left (narrower only in a narrow window); the chain gets the rest.
        const float scale = juce::jlimit(0.6f, 1.0f, (float) (getWidth() - minChainW) / (float) instrumentW);
        const int width = juce::roundToInt(scale * (float) instrumentW);
        revert.setBounds(8 + width - 124, 6, 124, 22);
        divider = 8 + width + 8;
        if (chain != nullptr)
        {
            const int eqW = juce::jlimit(180, 340, (getWidth() - divider) / 2);
            eqCurve.setBounds(divider + 8, headerH, eqW, height - headerH - 10);
            const int chainX = divider + 8 + eqW + 4;
            chainView.setBounds(chainX, headerH - 15, getWidth() - chainX - 4, height - headerH + 11);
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
                    total += boxW + extraWidth(group);
                }
            const float stretch = (float) width / (float) juce::jmax(1, total);   // both rows end at the same place
            float x = 8.0f;
            // Five settings of an instrument sit a little closer, so that the view does not grow for them.
            const int extraStep = extraCount > 4 ? 18 : lineH;
            int h = 30;
            for (const auto& group : groups)
                if (group.row == row && shownGroup(group))
                    h = juce::jmax(h, 30 + rowsOf(group) * (group.title == extraTitle ? extraStep : lineH));
            for (auto& group : groups)
            {
                if (group.row != row)
                    continue;
                if (! shownGroup(group))
                {
                    group.area = {};
                    continue;
                }
                const int extra = extraWidth(group);
                const float w = stretch * (float) (boxW + extra);
                group.area = { juce::roundToInt(x), y, juce::roundToInt(x + w) - juce::roundToInt(x), h };
                const int listW = extra > 0 ? juce::roundToInt(w * (float) boxW / (float) (boxW + extra)) : group.area.getWidth();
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
    static constexpr int sideEqH = 150, sideTop = 40, sidePluginH = 184, graphicH = 58, sideLineH = 21, sideTitleH = 17, twoColumnsFrom = 420;
    struct Group;

    int rowsOf(const Group& g) const
    {
        if (g.title == extraTitle)
            return extraCount;
        return g.title == "FILTER" && drumsShown() ? g.count - 1 : g.count;   // (drums: no Glide, the last one)
    }
    bool drumsShown() const { return extrasFor == (int) Instrument::drums; }
    bool hasGraphic(const Group& g) const { return g.title == "AMP ENVELOPE" || (g.title == "FILTER" && ! drumsShown()); }
    int extraWidth(const Group& g) const { return g.title == "FILTER" && drumsShown() ? 0 : g.extra; }   // room for a picture
    int labelWidth() const { return side ? 66 : labelW; }
    int valueWidth() const { return side ? 52 : valueW; }
    int sideRight() const   // where the buttons end: 12 from the column's edge (which includes a scroll bar)
    {
        const auto* holder = getParentComponent();
        const auto* view = holder != nullptr ? holder->getParentComponent() : nullptr;
        return juce::jmin(getWidth() - 4, (view != nullptr ? view->getWidth() : getWidth()) - 12);
    }

    // Where the boxes go in the column: two beside each other when there is room, each into the shorter side.
    // One entry per group (empty: not shown); returns where they end.
    int sideBoxes(int width, std::vector<juce::Rectangle<int>>& boxes) const
    {
        boxes.assign(groups.size(), {});
        if (pluginTrack)
            return sideTop + sidePluginH;
        const int columns = width >= twoColumnsFrom ? 2 : 1, boxWidth = (width - 12) / columns;
        int y[2] = { sideTop, sideTop };
        for (size_t i = 0; i < groups.size(); ++i)
        {
            const auto& group = groups[i];
            if (! shownGroup(group))
                continue;
            const int c = columns == 2 && y[1] < y[0] ? 1 : 0;
            const int h = sideTitleH + 20 + rowsOf(group) * sideLineH + (hasGraphic(group) ? graphicH : 0);
            boxes[i] = { 6 + c * boxWidth, y[c], boxWidth, h };
            y[c] += h;
        }
        return juce::jmax(y[0], y[1]);
    }

    void resizedSide()
    {
        const int width = getWidth();
        // One row: the name at the left; at the right "Revert", then the two dock buttons beside the x.
        const int right = sideRight();
        pin.setBounds(right - 92, 10, 28, 22);
        pinSide.setBounds(right - 60, 10, 28, 22);
        const int revertW = revert.getBestWidthForHeight(22);
        revert.setBounds(right - 100 - revertW, 10, revertW, 22);
        std::vector<juce::Rectangle<int>> boxes;
        const int end = sideBoxes(width, boxes);
        if (pluginTrack)
        {
            pluginBox = { 8, sideTop, width - 16, sidePluginH };
            openPlugin.setBounds(pluginBox.getCentreX() - 80, sideTop + 76, 160, 32);
            const int rowW = juce::jmin(340, width - 36);
            for (auto& group : groups)
                if (group.title == "OUTPUT")
                    knobs[(size_t) group.first]->slider.setBounds(pluginBox.getCentreX() - rowW / 2 + labelWidth(), sideTop + 150, rowW - labelWidth() - valueWidth(), sideLineH);
        }
        else
            for (size_t g = 0; g < groups.size(); ++g)
            {
                auto& group = groups[g];
                group.area = boxes[g];
                if (group.area.isEmpty())
                    continue;
                const int top = group.area.getY() + sideTitleH + 12, w = group.area.getWidth();
                for (int i = 0; i < group.count; ++i)
                    knobs[(size_t) (group.first + i)]->slider.setBounds(group.area.getX() + 8 + labelWidth(), top + i * sideLineH, juce::jmax(20, w - 14 - labelWidth() - valueWidth()), sideLineH);
                const juce::Rectangle<int> spare(group.area.getX() + 10, top + rowsOf(group) * sideLineH + 1, w - 20, graphicH - 3);
                if (group.title == "AMP ENVELOPE")
                    curve.setBounds(spare);
                else if (group.title == "FILTER")
                    pad.setBounds(spare);
            }
        eqCurve.setBounds(14, end + 8, width - 28, sideEqH - 14);
        if (chain != nullptr)
        {
            const int h = chain->heightFor(width - 12);
            chainView.setBounds(6, end + sideEqH + 4, width - 12, h);
            chain->setSize(width - 12, h);
            chain->repaint();
        }
    }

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
    bool shownGroup(const Group& g) const
    {
        if (g.title == "AMP ENVELOPE" && extrasFor >= 0 && ! instrumentHasEnvelope((Instrument) extrasFor))
            return false;
        if (extrasFor == (int) Instrument::drums && (g.title == "PITCH LFO" || g.title == "OSCILLATOR 2" || g.title == "UNISON"))
            return false;
        return g.title != extraTitle || extraCount > 0;
    }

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
        int w = chainView.getWidth();
        if (w <= 0)
            return;
        if (chain->heightFor(w) > chainView.getHeight())
            w -= chainView.getScrollBarThickness();
        chain->setSize(w, juce::jmax(chainView.getHeight(), chain->heightFor(w)));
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
    int divider = 0, resizeFrom = 0;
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
    EqCurve eqCurve;
    juce::TextButton revert { "Revert to default" }, close;
    DockButton pin, pinSide;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<Group> groups;
    juce::String shown;
};
