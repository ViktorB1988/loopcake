#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "BeatMaker.h"
#include "DrumEditor.h"
#include "DrumIcons.h"
#include "MelodyRecorderPanel.h"   // (RecorderButton)
#include "Palette.h"

// The popup of the Beat builder: the loop as a grid of drums and 16ths, and the 16 pads below it. It covers the window,
// so that the project cannot be touched by mouse while it is open.
class BeatBuilderPanel : public juce::Component, private juce::Timer
{
public:
    std::function<void()> onClose, onAdd, onKeep, onUsed;   // (onUsed: the keys belong to the app again)
    std::function<double()> latencySeconds;
    std::function<void()> onKitChanged;   // drum names, sounds or order changed: other views follow
    bool eraseHeld = false;   // Func on the Launchkey: a pad then erases its drum

    // The drum of pad `i` (0..7 the top row), laid out as the keyboard's own drum layout.
    static int padDrum(int i) { return drumLibrary().drumAt(i); }

    // The grid's rows from the top, in the order the pads read: their top row, then the bottom one.
    static int rowDrum(int row) { return padDrum(row); }

    explicit BeatBuilderPanel(BeatMaker& m) : beat(m)
    {
        static const char* starterNames[] = { "Empty", "Rock", "House", "Hip-hop" };
        for (int i = 0; i < 4; ++i)
        {
            starters[i].setButtonText(starterNames[i]);
            starters[i].onClick = [this, i] { beat.start((BeatMaker::Starter) i); used(); };
        }
        static const int barCounts[] = { 1, 2, 4 };
        for (int i = 0; i < 3; ++i)
        {
            barButtons[i].setButtonText(juce::String(barCounts[i]) + (i == 0 ? " bar" : " bars"));
            barButtons[i].onClick = [this, i] { beat.setBars(barCounts[i]); used(); };
        }
        play.onClick = [this] { togglePlay(); };
        click.onClick = [this] { clickOn = ! clickOn; beat.setMetronome(clickOn); used(); };
        undo.set(RecorderButton::Icon::undo, "Undo (Ctrl+Z)");
        undo.onClick = [this] { undoStep(); };
        add.set(RecorderButton::Icon::add, "Add to track");
        add.onClick = [this] { if (onAdd) onAdd(); };
        keep.set(RecorderButton::Icon::save, "Save to Beats for inspiration");
        keep.onClick = [this] { if (onKeep) onKeep(); };
        close.setButtonText(juce::String::charToString(0x00d7));
        close.setTooltip("Close (Esc)");
        close.onClick = [this] { if (onClose) onClose(); };
        for (auto* b : buttons())
        {
            b->setWantsKeyboardFocus(false);
            b->setMouseClickGrabsKeyboardFocus(false);
            addAndMakeVisible(b);
        }
        setUp(tempo, 40.0, 240.0, " BPM");
        setUp(swing, 0.0, 100.0, " %");
        setUp(loose, 0.0, 100.0, " %");
        setUp(strength, 40.0, 130.0, " %");
        tempo.onValueChange = [this] { beat.setBpm(tempo.getValue()); used(); };
        swing.onValueChange = [this] { setFeel(0, (float) (swing.getValue() / 100.0)); };
        loose.onValueChange = [this] { setFeel(1, (float) (loose.getValue() / 100.0)); };
        strength.onValueChange = [this] { setFeel(2, (float) ((strength.getValue() - 40.0) / 90.0)); };
        setMouseClickGrabsKeyboardFocus(false);
        editor.onChange = [this](const DrumSound& s)
        {
            if (editor.isForHit())
                return setHitSound(s);
            drumkit::set(editing, s);   // its pad plays it like this, saved or not
            repaint();
        };
        editor.onSave = [this](const juce::String& name, const DrumSound& s)
        {
            if (editor.isForHit())
            {
                keepHit();
                return used();
            }
            if (asNew)
                drumLibrary().assign(editing, {});   // (the custom drum it came from stays as it was)
            drumLibrary().store(editing, name, s);
            editor.setVisible(false);
            beat.audition(editing);
            kitChanged();
        };
        editor.onCancel = [this] { cancelEditor(); };
        editor.onReset = [this]
        {
            const DrumSound plain = drumkit::get(editing);
            editor.setSound(plain);
            setHitSound(plain);
        };
        addChildComponent(editor);
    }

    // The drum the editor is open for (-1: closed). Its pad is blue, and only tries it out: nothing goes into the loop.
    int editedDrum() const { return editor.isVisible() ? editing : -1; }

    // Closes the drum editor without keeping anything. False: it was not open.
    bool cancelEditor()
    {
        if (! editor.isVisible())
            return false;
        editor.setVisible(false);
        if (editor.isForHit())
        {
            if (hitChanged && beat.revision() == hitRevision)
                beat.undo();   // nothing else happened since: as if it was never touched
            else if (hitChanged)
                beat.setTone(editing, hitStep, toneBefore);
        }
        else
            drumLibrary().apply();
        used();
        return true;
    }

    // What the popup is about: its title and what the "add" button does. Call before opened().
    void setTarget(const juce::String& newTitle, const juce::String& addTip)
    {
        title = newTitle;
        add.set(RecorderButton::Icon::add, addTip);
    }

    void opened()
    {
        selected = 0;
        fromStep = -1;
        dragging = painting = false;
        eraseHeld = false;
        clickOn = true;
        beat.setMetronome(true);
        tempo.setValue(beat.bpm(), juce::dontSendNotification);
        syncFeel();
        refresh();
        startTimerHz(60);
    }
    void closed()
    {
        keepHit();
        cancelEditor();
        stopTimer();
    }

    void togglePlay()
    {
        if (beat.isRunning())
            beat.stop();
        else
            beat.start();
        used();
    }
    void undoStep()
    {
        keepHit();
        beat.undo();
        used();
    }
    // Pad or its picture: plays the drum, or erases it while Func is held.
    void pad(int i, float velocity)
    {
        const int drum = padDrum(i);
        selected = drum;
        if (drum == editedDrum())
        {
            beat.audition(drum, velocity, editor.isForHit() ? beat.tone(drum, hitStep) : 0);
            flash[drum] = juce::Time::getMillisecondCounter() + 150;
        }
        else if (eraseHeld)
            beat.erase(drum);
        else
        {
            beat.tap(drum, velocity);
            flash[drum] = juce::Time::getMillisecondCounter() + 150;
        }
        repaint();
    }
    bool isSounding(int drum) const
    {
        if (flash[drum] > juce::Time::getMillisecondCounter())
            return true;
        if (! beat.isRunning())
            return false;
        const double now = heard();
        for (const auto& n : beat.notes())
            if (n.pitch == drumFirstNote + drum && now >= n.start && now < n.start + 0.25)
                return true;
        return false;
    }
    // Knob 0 swing, 1 loose, 2 strength; 0..1.
    void setFeel(int knob, float v)
    {
        (knob == 0 ? beat.swing : knob == 1 ? beat.loose : beat.strength) = knob == 2 ? 0.4f + 0.9f * v : v;
        beat.feelChanged();
        syncFeel();
        used();
    }
    float feel(int knob) const { return knob == 0 ? beat.swing : knob == 1 ? beat.loose : (beat.strength - 0.4f) / 0.9f; }

    void refresh()
    {
        play.set(beat.isRunning() ? RecorderButton::Icon::stop : RecorderButton::Icon::play, beat.isRunning() ? "Stop (Space)" : "Play (Space)");
        click.set(RecorderButton::Icon::click, clickOn ? "Click is on" : "Click is off");
        undo.setEnabled(beat.canUndo());
        add.setEnabled(! beat.isEmpty());
        keep.setEnabled(! beat.isEmpty());
        for (auto* b : buttons())
        {
            b->setColour(juce::TextButton::buttonColourId, Palette::control);
            b->setColour(juce::TextButton::textColourOffId, Palette::text);
        }
        if (clickOn)
            click.setColour(juce::TextButton::buttonColourId, beatBlue);
        for (int i = 0; i < 3; ++i)
            if (beat.loopBars() == (i == 2 ? 4 : i + 1))
                barButtons[i].setColour(juce::TextButton::buttonColourId, beatBlue);
        for (auto* s : { &tempo, &swing, &loose, &strength })
        {
            s->setColour(juce::Slider::textBoxTextColourId, Palette::text);
            s->setColour(juce::Slider::trackColourId, beatBlue);
            s->setColour(juce::Slider::textBoxBackgroundColourId, Palette::bg);
            s->setColour(juce::Slider::textBoxOutlineColourId, Palette::panelEdge);
        }
        repaint();
    }

    void resized() override
    {
        const auto b = box();
        placeEditor();
        close.setBounds(b.getRight() - 36, b.getY() + 10, 26, 22);
        int x = b.getX() + 130;
        for (auto& s : starters)
        {
            s.setBounds(x, b.getY() + 10, 70, 24);
            x += 76;
        }
        x += 24;
        for (auto& s : barButtons)
        {
            s.setBounds(x, b.getY() + 10, 56, 24);
            x += 62;
        }
        const int y = b.getBottom() - 38;
        play.setBounds(b.getX() + 12, y, 44, 28);
        click.setBounds(b.getX() + 62, y, 44, 28);
        undo.setBounds(b.getX() + 112, y, 44, 28);
        add.setBounds(b.getRight() - 56, y, 44, 28);
        keep.setBounds(b.getRight() - 106, y, 44, 28);
        const int room = keep.getX() - 12 - (b.getX() + 168), each = room / 4;
        juce::Slider* sliders[] = { &tempo, &swing, &loose, &strength };
        for (int i = 0; i < 4; ++i)
            sliders[i]->setBounds(b.getX() + 168 + i * each + 52, y, each - 60, 28);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colours::black.withAlpha(0.45f));
        const auto b = box().toFloat();
        g.setColour(Palette::rowWhite);
        g.fillRoundedRectangle(b, 10.0f);
        g.setColour(Palette::panelEdge);
        g.drawRoundedRectangle(b, 10.0f, 1.0f);
        g.setColour(Palette::text);
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(14.0f), juce::Font::bold)));
        g.drawText(title, box().getX() + 12, box().getY() + 13, 110, 18, juce::Justification::left);

        const auto tc = beatBlue;
        const auto grid = gridArea();
        const int steps = beat.steps(), perBar = beat.stepsPerBar();
        const float rowH = (float) grid.getHeight() / (float) drumPads, stepW = (float) grid.getWidth() / (float) steps;
        g.setFont(Palette::fs(juce::jlimit(9.0f, 11.0f, rowH - 3.0f)));
        for (int row = 0; row < drumPads; ++row)
        {
            const int drum = rowDrum(row);
            const float y = (float) grid.getY() + (float) row * rowH;
            if (moving && row == moveTo)   // where the dragged drum would go
            {
                g.setColour(beatBlue.withAlpha(0.35f));
                g.fillRect((float) box().getX() + 8.0f, y, (float) labelW - 4.0f, rowH);
            }
            g.setColour(beat.hasDrum(drum) ? Palette::text : Palette::dim);
            DrumIcons::draw(g, drumLibrary().sound(drum).base, { (float) box().getX() + 12.0f, y + 1.0f, 18.0f, rowH - 2.0f },
                            beat.hasDrum(drum) ? Palette::text : Palette::dim);
            g.drawText(drumLibrary().name(drum), box().getX() + 36, (int) y, labelW - 38, (int) rowH, juce::Justification::centredLeft);
            {   // the grip: the names can be dragged into another order
                g.setColour(Palette::dim.withAlpha(0.7f));
                for (int k = 0; k < 6; ++k)
                    g.fillRect((float) grid.getX() - 12.0f + (float) (k % 2) * 4.0f, y + rowH * 0.5f - 4.0f + (float) (k / 2) * 3.5f, 2.0f, 2.0f);
            }
            for (int s = 0; s < steps; ++s)
            {
                const juce::Rectangle<float> cell((float) grid.getX() + (float) s * stepW + 1.0f, y + 1.0f, stepW - 2.0f, rowH - 2.0f);
                const bool strong = (s / 4) % 2 == 0;
                const bool leaving = dragging && drum == fromDrum && s == fromStep;
                const float v = beat.velocity(drum, s);
                g.setColour(v >= 0.0f ? tc.withMultipliedAlpha(leaving ? 0.15f : 0.3f)
                                      : Palette::bg.interpolatedWith(Palette::control, strong ? 0.35f : 0.0f));
                g.fillRoundedRectangle(cell, 2.5f);
                if (v >= 0.0f)   // filled as high as it is loud
                {
                    g.setColour(tc.withMultipliedAlpha(leaving ? 0.3f : 1.0f));
                    g.fillRoundedRectangle(cell.withTrimmedTop(cell.getHeight() * (1.0f - v)), 2.0f);
                    if (beat.tone(drum, s) != 0)   // a dot: this hit has its own sound
                    {
                        g.setColour(juce::Colours::white);
                        g.fillEllipse(cell.getCentreX() - 2.0f, cell.getCentreY() - 2.0f, 4.0f, 4.0f);
                    }
                    if (editor.isVisible() && editor.isForHit() && drum == editing && s == hitStep)
                    {
                        g.setColour(Palette::text);
                        g.drawRoundedRectangle(cell, 2.5f, 2.0f);
                    }
                }
                if (dragging && drum == toDrum && s == toStep)   // where the dragged hit would go
                {
                    g.setColour(tc.withAlpha(0.6f));
                    g.fillRoundedRectangle(cell, 2.5f);
                    g.setColour(Palette::text);
                    g.drawRoundedRectangle(cell, 2.5f, 1.5f);
                }
            }
        }
        g.setColour(Palette::panelEdge);
        for (int s = perBar; s < steps; s += perBar)
            g.fillRect((float) grid.getX() + (float) s * stepW - 1.0f, (float) grid.getY(), 2.0f, (float) grid.getHeight());
        if (beat.isRunning())
        {
            const float x = (float) grid.getX() + (float) (heard() / beat.length()) * (float) grid.getWidth();
            g.setColour(Palette::playhead);
            g.fillRect(x - 1.0f, (float) grid.getY(), 2.0f, (float) grid.getHeight());
        }

        // the volume of the hits of one drum, as bars to drag
        const auto lane = laneArea();
        g.setColour(Palette::bg);
        g.fillRoundedRectangle(lane.toFloat(), 4.0f);
        g.setColour(Palette::text);
        g.setFont(Palette::fs(11.0f));
        g.drawText("Volume", box().getX() + 12, lane.getY() + 6, labelW - 8, 14, juce::Justification::left);
        g.setColour(Palette::dim);
        g.drawText(drumLibrary().name(selected), box().getX() + 12, lane.getY() + 22, labelW - 8, 14, juce::Justification::left);
        for (int s = 0; s < steps; ++s)
            if (const float v = beat.velocity(selected, s); v >= 0.0f)
            {
                g.setColour(tc);
                g.fillRect((float) grid.getX() + (float) s * stepW + 1.0f, (float) lane.getBottom() - v * (float) (lane.getHeight() - 4),
                           juce::jmax(2.0f, stepW - 2.0f), v * (float) (lane.getHeight() - 4));
            }

        g.setFont(Palette::fs(11.0f));
        g.setColour(Palette::dim);
        g.drawText("Pads land in the loop. Volume: drag the bars or wheel on a hit. Right-click a hit for its own sound, a name or pad for the drum's. Drag those to re-order.",
                   box().getX() + 12, padArea(0).getY() - 20, box().getWidth() - 24, 16, juce::Justification::centredLeft);
        for (int i = 0; i < 16; ++i)
        {
            const int drum = padDrum(i);
            const auto r = padArea(i).toFloat();
            const bool on = isSounding(drum);
            if (drum == editedDrum())
                g.setColour(on ? beatBlue.brighter(0.5f) : beatBlue);
            else
                g.setColour(on ? tc : beat.hasDrum(drum) ? Palette::control.interpolatedWith(tc, 0.35f) : Palette::control);
            g.fillRoundedRectangle(r, 6.0f);
            g.setColour(drum == editedDrum() ? juce::Colours::white : Palette::panelEdge);   // (the edited one stands out)
            g.drawRoundedRectangle(r, 6.0f, drum == editedDrum() ? 2.0f : 1.0f);
            if (moving && i == moveTo)
            {
                g.setColour(beatBlue);
                g.drawRoundedRectangle(r.reduced(1.0f), 6.0f, 2.5f);
            }
            const auto ink = on || drum == editedDrum() ? juce::Colours::white : Palette::text;
            g.setColour(ink);
            DrumIcons::draw(g, drumLibrary().sound(drum).base, r.withTrimmedBottom(15.0f).withTrimmedTop(4.0f), ink);
            g.setColour(ink);
            g.drawFittedText(drumLibrary().name(drum), padArea(i).reduced(3, 1).removeFromBottom(14), juce::Justification::centred, 1);
        }
        static const char* labels[] = { "Tempo", "Swing", "Feel", "Strength" };
        const juce::Slider* sliders[] = { &tempo, &swing, &loose, &strength };
        g.setColour(Palette::dim);
        for (int i = 0; i < 4; ++i)
            g.drawText(labels[i], sliders[i]->getX() - 54, sliders[i]->getY(), 50, sliders[i]->getHeight(), juce::Justification::centredRight);
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const auto grid = gridArea();
        if (! grid.contains(e.getPosition()) || w.deltaY == 0.0f)
            return;
        const int drum = rowDrum(juce::jlimit(0, drumPads - 1, (e.y - grid.getY()) * drumPads / juce::jmax(1, grid.getHeight())));
        const int s = stepAt(e.x);
        const float v = beat.velocity(drum, s);
        if (v < 0.0f)
            return;
        const auto now = juce::Time::getMillisecondCounter();
        if (now - wheelAt > 600 || drum != selected)   // one undo step for one go at the wheel
            beat.beginVolume();
        wheelAt = now;
        selected = drum;
        beat.setVelocity(drum, s, v + (w.deltaY > 0.0f ? 0.08f : -0.08f));
        used();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (moveFrom >= 0)
        {
            if (! moving && e.getDistanceFromDragStart() < 6)
                return;
            moving = true;
            if (const int to = placeAt(e.getPosition()); to >= 0)
                moveTo = to;
            repaint();
            return;
        }
        if (painting)
            return setVolume(e);
        if (fromStep < 0 || (! dragging && e.getDistanceFromDragStart() < 5))
            return;
        dragging = true;
        const auto grid = gridArea();
        toDrum = rowDrum(juce::jlimit(0, drumPads - 1, (e.y - grid.getY()) * drumPads / juce::jmax(1, grid.getHeight())));
        toStep = juce::jlimit(0, beat.steps() - 1, (e.x - grid.getX()) * beat.steps() / juce::jmax(1, grid.getWidth()));
        repaint();
    }
    // A hit pressed and let go without moving is taken away.
    void mouseUp(const juce::MouseEvent&) override
    {
        painting = false;
        if (moveFrom >= 0)
        {
            if (moving && moveTo != moveFrom)
            {
                drumLibrary().move(moveFrom, moveTo);
                kitChanged();
            }
            moveFrom = -1;
            moving = false;
            repaint();
            return;
        }
        if (fromStep < 0)
            return;
        if (dragging)
            beat.move(fromDrum, fromStep, toDrum, toStep);
        else if (beat.has(fromDrum, fromStep))
            beat.toggle(fromDrum, fromStep);
        fromStep = -1;
        dragging = false;
        used();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        fromStep = -1;
        dragging = painting = moving = false;
        moveFrom = -1;
        if (laneArea().contains(e.getPosition()))
        {
            painting = true;
            beat.beginVolume();
            return setVolume(e);
        }
        for (int i = 0; i < 16; ++i)
            if (padArea(i).contains(e.getPosition()))
            {
                if (e.mods.isPopupMenu())
                    drumMenu(padDrum(i));
                else
                {
                    pad(i, 0.8f);
                    refresh();
                    moveFrom = moveTo = i;   // (dragged away: it moves)
                }
                return;
            }
        const auto grid = gridArea();
        const int row = (e.y - grid.getY()) * drumPads / juce::jmax(1, grid.getHeight());
        if (e.y < grid.getY() || row >= drumPads || e.x < box().getX() || e.x >= grid.getRight())
            return;
        const int drum = rowDrum(row);
        selected = drum;
        if (e.x >= grid.getX())   // a cell: an empty one gets a hit, a hit can be dragged or (let go in place) removed
        {
            const int s = (e.x - grid.getX()) * beat.steps() / juce::jmax(1, grid.getWidth());
            if (e.mods.isPopupMenu() && beat.has(drum, s))
                return openHitEditor(drum, s);
            keepHit();
            if (! beat.has(drum, s))
                beat.toggle(drum, s);
            else
            {
                fromDrum = toDrum = drum;
                fromStep = toStep = s;
            }
        }
        else if (e.mods.isPopupMenu())   // the drum's name
            return drumMenu(drum);
        else
            moveFrom = moveTo = row;
        used();
    }

private:
    // The place (row or pad, the same numbering) under the mouse; -1: none.
    int placeAt(juce::Point<int> p) const
    {
        for (int i = 0; i < 16; ++i)
            if (padArea(i).expanded(3).contains(p))
                return i;
        const auto grid = gridArea();
        if (p.y >= grid.getY() && p.y < grid.getBottom() && p.x >= box().getX() && p.x < grid.getX())
            return juce::jlimit(0, drumPads - 1, (p.y - grid.getY()) * drumPads / juce::jmax(1, grid.getHeight()));
        return -1;
    }
    void kitChanged()
    {
        used();
        if (onKitChanged)
            onKitChanged();
    }
    // Keeps what the editor did to a hit and closes it. A drum's editor is left alone.
    void keepHit()
    {
        if (editor.isVisible() && editor.isForHit())
        {
            editor.setVisible(false);
            repaint();
        }
    }
    void openHitEditor(int drum, int atStep)
    {
        keepHit();
        cancelEditor();
        editing = drum;
        selected = drum;
        hitStep = atStep;
        toneBefore = beat.tone(drum, atStep);
        hitChanged = false;
        DrumSound s = drumkit::get(drum);
        applyDrumTone(toneBefore, s);
        const int perBeat = 4, perBar = juce::jmax(1, beat.stepsPerBar());
        editor.showHit(drumLibrary().name(drum) + " at " + juce::String(atStep / perBar + 1) + "." + juce::String(atStep % perBar / perBeat + 1)
                           + "." + juce::String(atStep % perBeat + 1), s);
        placeEditor();
        editor.toFront(false);
        used();
    }
    // The hit's editor goes to the side the hit is not on.
    void placeEditor()
    {
        const auto grid = gridArea();
        const bool hit = editor.isForHit(), left = hit && hitStep >= beat.steps() / 2;
        editor.setBounds(left ? grid.getX() + 6 : grid.getRight() - DrumEditor::width - 6, grid.getY() + 6,
                         DrumEditor::width, hit ? DrumEditor::hitHeight : DrumEditor::height);
    }
    void setHitSound(const DrumSound& s)
    {
        if (! beat.has(editing, hitStep))
            return;
        if (! hitChanged)
            beat.beginVolume();   // one undo step for this hit
        hitChanged = true;
        const auto tone = packDrumTone(s);
        beat.setTone(editing, hitStep, tone == packDrumTone(drumkit::get(editing)) ? 0 : tone);
        hitRevision = beat.revision();
        used();
    }
    void openEditor(int drum, bool makeNew)
    {
        keepHit();
        editing = drum;
        selected = drum;
        const auto& lib = drumLibrary();
        const bool own = lib.custom(lib.slot[drum]) != nullptr;
        asNew = makeNew && own;
        editor.show(own && ! makeNew ? "Change " + lib.name(drum) : "New drum from " + lib.name(drum),
                    own && ! makeNew ? lib.name(drum) : "My " + lib.name(drum), lib.sound(drum));
        placeEditor();
        editor.toFront(false);
        repaint();
    }
    void drumMenu(int drum)
    {
        keepHit();
        cancelEditor();
        auto& lib = drumLibrary();
        const bool own = lib.custom(lib.slot[drum]) != nullptr;
        juce::PopupMenu m, use;
        for (int k = 0; k < (int) lib.drums.size(); ++k)
            use.addItem(100 + k, lib.drums[(size_t) k].name, true, lib.slot[drum] == lib.drums[(size_t) k].id);
        if (! lib.drums.empty())
            use.addSeparator();
        static const struct { const char* title; int sounds[9]; } families[] = {
            { "Kicks", { 0, 12, 16, 17, 18, -1 } }, { "Snares and claps", { 1, 13, 19, 20, 3, 21, 2, -1 } },
            { "Hats and cymbals", { 4, 5, 22, 23, 9, 24, 25, 10, 26 } }, { "Toms", { 6, 7, 8, -1 } },
            { "Percussion", { 11, 14, 30, 15, 27, 28, 29, 31, -1 } } };
        for (const auto& family : families)
        {
            juce::PopupMenu sounds;
            for (const int k : family.sounds)
            {
                if (k < 0)
                    break;
                sounds.addItem(300 + k, drumName(k), true, ! own && lib.sound(drum).base == k);
            }
            use.addSubMenu(family.title, sounds);
        }
        m.addSectionHeader(lib.name(drum));
        if (own)
            m.addItem(1, "Change this drum...");
        m.addItem(2, "New drum from this...");
        m.addSubMenu("Use another sound", use);
        m.addItem(3, juce::String("Back to ") + drumName(drum), lib.slot[drum].isNotEmpty());
        if (own)
            m.addItem(4, "Delete this custom drum");
        m.addSeparator();
        m.addItem(5, "Erase from the loop", beat.hasDrum(drum));
        juce::Component::SafePointer<BeatBuilderPanel> safe(this);
        m.showMenuAsync(juce::PopupMenu::Options(), [safe, drum](int id)
        {
            if (safe == nullptr || id == 0)
                return;
            auto& self = *safe;
            auto& kit = drumLibrary();
            if (id == 1 || id == 2)
                return self.openEditor(drum, id == 2);
            if (id == 5)
            {
                self.beat.erase(drum);
                return self.used();
            }
            if (id == 3)
                kit.assign(drum, {});
            else if (id == 4)
                kit.remove(kit.slot[drum]);
            else if (id >= 300)
                kit.assign(drum, "b" + juce::String(id - 300));
            else if (id - 100 < (int) kit.drums.size())
                kit.assign(drum, kit.drums[(size_t) (id - 100)].id);
            self.beat.audition(drum);
            self.kitChanged();
        });
    }
    int stepAt(int x) const
    {
        const auto grid = gridArea();
        return juce::jlimit(0, beat.steps() - 1, (x - grid.getX()) * beat.steps() / juce::jmax(1, grid.getWidth()));
    }
    void setVolume(const juce::MouseEvent& e)
    {
        const auto lane = laneArea();
        beat.setVelocity(selected, stepAt(e.x), (float) (lane.getBottom() - e.y) / (float) juce::jmax(1, lane.getHeight() - 4));
        used();
    }
    juce::Rectangle<int> laneArea() const
    {
        const auto grid = gridArea();
        return { grid.getX(), grid.getBottom() + 4, grid.getWidth(), 46 };
    }
    juce::Rectangle<int> box() const
    {
        return getLocalBounds().withSizeKeepingCentre(juce::jmin(1100, getWidth() - 40), juce::jmin(690, getHeight() - 40));
    }
    juce::Rectangle<int> gridArea() const
    {
        const auto b = box();
        return { b.getX() + 12 + labelW, b.getY() + 46, b.getWidth() - 24 - labelW, juce::jmax(150, b.getHeight() - 46 - 222) };
    }
    juce::Rectangle<int> padArea(int i) const
    {
        const auto b = box();
        const int w = (b.getWidth() - 24) / 8, top = b.getBottom() - 140;
        return { b.getX() + 12 + (i % 8) * w, top + (i / 8) * 46, w - 6, 40 };
    }
    double heard() const
    {
        const double delay = latencySeconds ? juce::jlimit(0.0, 0.3, latencySeconds()) * beat.bpm() / 60.0 : 0.0;
        return std::fmod(beat.position() - delay + beat.length(), beat.length());
    }
    void used()
    {
        refresh();
        if (onUsed)
            onUsed();
    }
    void setUp(juce::Slider& s, double lo, double hi, const char* suffix)
    {
        s.setSliderStyle(juce::Slider::LinearBar);
        s.setRange(lo, hi, 1.0);
        s.setTextValueSuffix(suffix);
        s.setWantsKeyboardFocus(false);
        s.setMouseClickGrabsKeyboardFocus(false);
        addAndMakeVisible(s);
    }
    void syncFeel()
    {
        swing.setValue(beat.swing * 100.0, juce::dontSendNotification);
        loose.setValue(beat.loose * 100.0, juce::dontSendNotification);
        strength.setValue(beat.strength * 100.0, juce::dontSendNotification);
    }
    std::vector<juce::TextButton*> buttons()
    {
        return { &starters[0], &starters[1], &starters[2], &starters[3], &barButtons[0], &barButtons[1], &barButtons[2],
                 &play, &click, &undo, &keep, &add, &close };
    }
    void timerCallback() override
    {
        if (editor.isVisible() && editor.isForHit() && ! beat.has(editing, hitStep))
            keepHit();   // (the hit is gone: erased, or a shorter loop)
        const double delay = latencySeconds ? juce::jlimit(0.0, 0.3, latencySeconds()) : 0.0;
        if (beat.collect(delay * beat.bpm() / 60.0))
            refresh();
        else
            repaint();
    }

    static constexpr int labelW = 128;
    DrumEditor editor;
    int editing = 0, moveFrom = -1, moveTo = -1;
    int hitStep = 0, hitRevision = 0;
    std::uint64_t toneBefore = 0;
    bool hitChanged = false;
    bool moving = false, asNew = false;
    BeatMaker& beat;
    juce::TextButton starters[4], barButtons[3], close;
    RecorderButton play, click, undo, add, keep;
    juce::String title { "Beat builder" };
    int selected = 0;
    bool painting = false;
    juce::uint32 wheelAt = 0;
    juce::Slider tempo, swing, loose, strength;
    juce::uint32 flash[drumPads] = {};
    bool clickOn = true, dragging = false;
    int fromDrum = 0, fromStep = -1, toDrum = 0, toStep = 0;
};
