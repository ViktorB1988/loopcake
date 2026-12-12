#include "PianoRollComponent.h"
#include "DrumKit.h"
#include "Palette.h"

namespace
{
    const juce::Colour bg       { 0xff2b1f38 };
    const juce::Colour rowWhite { 0xff36294a };
    const juce::Colour rowBlack { 0xff231a2e };
    const juce::Colour text     { 0xfffbeef8 };
    const juce::Colour dim      { 0xffb9a3c4 };
    const juce::Colour gridSub  { 0xff2f2340 };
    const juce::Colour gridBeat { 0xff473659 };
    const juce::Colour gridBar  { 0xff6e5a82 };
    const juce::Colour accent   { 0xffff85bd };
    const juce::Colour play     { 0xfffff0b8 };

    bool isBlackKey(int pitch)
    {
        const int pc = pitch % 12;
        return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    }
}

PianoRollComponent::PianoRollComponent(Song& s, Sequencer& q) : song(s), sequencer(q)
{
    snapButton.setButtonText(juce::String("Snap ") + snapNames[snapIndex]);
    snapButton.setWantsKeyboardFocus(false);
    snapButton.setMouseClickGrabsKeyboardFocus(false);
    snapButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff473659));
    snapButton.setColour(juce::TextButton::textColourOffId, text);
    snapButton.onClick = [this]
    {
        snapIndex = (snapIndex + 1) % 4;
        snapButton.setButtonText(juce::String("Snap ") + snapNames[snapIndex]);
        repaint();
    };
    addAndMakeVisible(snapButton);

    equalButton.setWantsKeyboardFocus(false);
    equalButton.setMouseClickGrabsKeyboardFocus(false);
    equalButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff473659));
    equalButton.setColour(juce::TextButton::textColourOffId, text);
    equalButton.setTooltip("Give the selected notes (or all) the length of the earliest one  [L]");
    equalButton.onClick = [this] { equalizeLengths(); };
    addAndMakeVisible(equalButton);

    gapButton.setWantsKeyboardFocus(false);
    gapButton.setMouseClickGrabsKeyboardFocus(false);
    gapButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff473659));
    gapButton.setColour(juce::TextButton::textColourOffId, text);
    gapButton.setTooltip("Same gap (one snap step) between all notes, keeping their lengths  [G]");
    gapButton.onClick = [this] { evenGaps(); };
    addAndMakeVisible(gapButton);

    closeGapToggle.setWantsKeyboardFocus(false);
    closeGapToggle.setMouseClickGrabsKeyboardFocus(false);
    closeGapToggle.setColour(juce::ToggleButton::textColourId, text);
    closeGapToggle.setTooltip("Ripple: when you delete, move or lengthen a note, later notes follow. Alt while dragging = opposite.");
    addAndMakeVisible(closeGapToggle);

    startTimerHz(20);   // watches the Alt key for the Ripple checkbox
    hScroll.addListener(this);
    hScroll.setAutoHide(false);
    hScroll.setColour(juce::ScrollBar::thumbColourId, juce::Colour(0xff7a62a0));
    addAndMakeVisible(hScroll);
}

Clip* PianoRollComponent::clip()
{
    if (trackIndex < 0 || trackIndex >= (int) song.tracks.size())
        return nullptr;
    auto& clips = song.tracks[(size_t) trackIndex].clips;
    return clipIndex >= 0 && clipIndex < (int) clips.size() ? &clips[(size_t) clipIndex] : nullptr;
}

const Clip* PianoRollComponent::clip() const
{
    if (trackIndex < 0 || trackIndex >= (int) song.tracks.size())
        return nullptr;
    const auto& clips = song.tracks[(size_t) trackIndex].clips;
    return clipIndex >= 0 && clipIndex < (int) clips.size() ? &clips[(size_t) clipIndex] : nullptr;
}

double PianoRollComponent::ppb() const
{
    const auto* c = clip();
    return c ? juce::jmax(10.0, (getWidth() - keyW - 12) / c->length) * zoomX : 40.0;
}

void PianoRollComponent::setClip(int track, int index)
{
    trackIndex = track;
    clipIndex = index;
    selection.clear();
    drag = Drag::none;
    needsCentre = true;
    zoomX = 1.0;
    viewStart = 0.0;
    repaint();
}

void PianoRollComponent::resized()
{
    snapButton.setBounds(getWidth() - 96, 1, 90, toolH - 3);
    equalButton.setBounds(getWidth() - 206, 1, 104, toolH - 3);
    gapButton.setBounds(getWidth() - 306, 1, 94, toolH - 3);
    closeGapToggle.setBounds(getWidth() - 406, 1, 96, toolH - 3);
    hScroll.setBounds(keyW, getHeight() - sbH, juce::jmax(0, getWidth() - keyW), sbH);
    updateScrollBar();
}

void PianoRollComponent::timerCallback()
{
    const bool alt = juce::ModifierKeys::getCurrentModifiersRealtime().isAltDown();
    if (alt != closeGapToggle.showInverted)
    {
        closeGapToggle.showInverted = alt;
        closeGapToggle.setAlpha(alt ? 0.5f : 1.0f);   // greyed while Alt flips the setting
        closeGapToggle.repaint();
    }
}

void PianoRollComponent::updateScrollBar()
{
    if (const auto* c = clip())
    {
        const double visible = (getWidth() - keyW - 12) / ppb();
        hScroll.setRangeLimits(0.0, c->length);
        hScroll.setCurrentRange(viewStart, juce::jmin(visible, c->length), juce::dontSendNotification);
    }
}

void PianoRollComponent::clampView()
{
    topPitch = juce::jlimit(visibleRows() - 1, 127, topPitch);
    if (const auto* c = clip())
    {
        const double visible = (getWidth() - keyW - 12) / ppb();
        viewStart = juce::jlimit(0.0, juce::jmax(0.0, c->length - visible), viewStart);
    }
}

// Zoom in/out around a point of the time axis (keeps the beat under the mouse in place).
void PianoRollComponent::zoomXAt(double factor, float anchorX)
{
    if (clip() == nullptr)
        return;
    const double anchor = beatAt(anchorX);
    zoomX = factor == 0.0 ? 1.0 : juce::jlimit(1.0, 32.0, zoomX * factor);
    viewStart = anchor - (anchorX - keyW) / ppb();
    clampView();
    repaint();
}

void PianoRollComponent::zoomYBy(double factor)
{
    rowH = factor == 0.0 ? 14 : juce::jlimit(8, 36, (int) std::round(rowH * factor));
    clampView();
    repaint();
}

void PianoRollComponent::centreOnNotes()
{
    needsCentre = false;
    int centre = 66;
    if (trackIndex < (int) song.tracks.size() && song.tracks[(size_t) trackIndex].instrument == Instrument::drums)
        centre = drumFirstNote + drumPads / 2;
    if (auto* c = clip(); c != nullptr && !c->notes.empty())
    {
        int lo = 127, hi = 0;
        for (auto& n : c->notes) { lo = juce::jmin(lo, n.pitch); hi = juce::jmax(hi, n.pitch); }
        centre = (lo + hi) / 2;
    }
    topPitch = centre + visibleRows() / 2;
    clampView();
}

juce::Rectangle<float> PianoRollComponent::noteRect(const Note& n) const
{
    return { xOf(n.start), yOf(n.pitch) + 1.0f, juce::jmax(3.0f, (float) (n.length * ppb())), (float) rowH - 2.0f };
}

// Notes cut off by shrinking the clip are kept but not shown or editable until the clip is longer again.
static bool outsideClip(const Note& n, const Clip& c) { return n.start < -1.0e-9 || n.start >= c.length - 1.0e-9; }

int PianoRollComponent::hitNote(float x, float y) const
{
    if (auto* c = clip())
        for (int i = (int) c->notes.size(); --i >= 0;)
            if (!outsideClip(c->notes[(size_t) i], *c) && noteRect(c->notes[(size_t) i]).contains(x, y))
                return i;
    return -1;
}

void PianoRollComponent::paint(juce::Graphics& g)
{
    g.fillAll(bg);
    auto* c = clip();
    if (c == nullptr)
        return;
    updateScrollBar();
    if (needsCentre)
        centreOnNotes();

    const int w = getWidth(), h = getHeight();
    const double scale = ppb();

    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(keyW, rulerH, w - keyW, h - rulerH);

        // Rows
        for (int p = topPitch; p >= 0; --p)
        {
            const float y = yOf(p);
            if (y > h) break;
            g.setColour(isBlackKey(p) ? rowBlack : rowWhite);
            g.fillRect((float) keyW, y, (float) (w - keyW), (float) rowH);
        }

        // Area after the end of the clip
        g.setColour(bg.withAlpha(0.6f));
        g.fillRect(xOf(c->length), (float) rulerH, (float) w, (float) h);

        // Vertical grid
        const double sub = snap();
        for (double b = 0.0; b <= c->length + 1e-9; b += sub)
        {
            const bool beat = std::fmod(b, 1.0) < 1e-9;
            const bool bar = std::fmod(c->start + b, 4.0) < 1e-9;
            g.setColour(bar ? gridBar : beat ? gridBeat : gridSub);
            g.drawVerticalLine((int) xOf(b), (float) rulerH, (float) h);
        }

        // Song bars: a clip often starts between beats (recording starts at the position line),
        // so the bar lines are placed by song position, not by the clip's own grid.
        g.setColour(gridBar);
        for (double B = std::ceil((c->start - 1e-9) / 4.0) * 4.0; B <= c->start + c->length + 1e-9; B += 4.0)
            g.drawVerticalLine((int) xOf(B - c->start), (float) rulerH, (float) h);

        // Notes
        for (int i = 0; i < (int) c->notes.size(); ++i)
        {
            const auto& note = c->notes[(size_t) i];
            if (outsideClip(note, *c))
                continue;
            const auto r = noteRect(note);
            const bool sel = selection.count(i) > 0;
            const double head = sequencer.getPositionBeats() - c->start;
            const bool sounding = sequencer.isPlaying() && head >= note.start && head < note.start + note.length;
            const auto sprinkle = Palette::pitchColour(note.pitch);
            const float corner = juce::jmin(r.getHeight(), r.getWidth()) * 0.5f;   // sprinkle: fully rounded ends
            g.setColour(sounding ? play : sel ? sprinkle.brighter(0.5f) : sprinkle.withAlpha(0.55f + 0.45f * note.velocity));
            g.fillRoundedRectangle(r, corner);
            g.setColour(sel ? juce::Colours::white : sprinkle.brighter(0.3f));
            g.drawRoundedRectangle(r, corner, 1.0f);
        }

        if (drag == Drag::rubber)
        {
            const auto rr = juce::Rectangle<float>(rubberStart, rubberEnd);
            g.setColour(accent.withAlpha(0.15f));
            g.fillRect(rr);
            g.setColour(accent);
            g.drawRect(rr, 1.0f);
        }

        // Playhead
        const double head = sequencer.getPositionBeats() - c->start;
        if (head >= 0.0 && head <= c->length)
        {
            g.setColour(play);
            g.drawVerticalLine((int) xOf(head), (float) rulerH, (float) h);
        }
    }

    // Ruler
    {
    const int rh = rulerH - toolH;
    juce::Graphics::ScopedSaveState rulerState(g);
    g.setColour(bg);
    g.fillRect(keyW, 0, w - keyW, rulerH);                    // toolbar strip + ruler background
    g.reduceClipRegion(keyW, toolH, w - keyW, rulerH - toolH);
    g.addTransform(juce::AffineTransform::translation(0.0f, (float) toolH));
    g.setFont(12.0f);
    // Ruler marks and bar numbers follow the song position (whole beats and bars), not the clip's start.
    for (double B = std::ceil(c->start - 1e-9); B <= c->start + c->length + 1e-9; B += 1.0)
    {
        const bool bar = std::fmod(B, 4.0) < 1e-9;
        const float x = xOf(B - c->start);
        g.setColour(bar ? dim : gridBeat.brighter(0.4f));
        g.drawVerticalLine((int) x, bar ? 2.0f : (float) rh - 7.0f, (float) rh);
        if (bar)
            g.drawText(juce::String((int) std::round(B / 4.0) + 1), (int) x + 4, 2, 40, 16, juce::Justification::left);
    }
    (void) scale;

    // Position line continues through the ruler, with a small handle.
    {
        const double head = sequencer.getPositionBeats() - c->start;
        if (head >= 0.0 && head <= c->length)
        {
            const float px = xOf(head);
            g.setColour(play);
            g.drawVerticalLine((int) px, 0.0f, (float) rh);
            juce::Path tri;
            tri.addTriangle(px - 5.0f, 0.0f, px + 5.0f, 0.0f, px, 7.0f);
            g.fillPath(tri);
        }
    }

    }

    if (pickingTemplate)
    {
        g.setColour(play);
        g.setFont(13.0f);
        g.drawText("Click the template note  (Esc cancels)", keyW + 8, 0, closeGapToggle.getX() - keyW - 16, toolH, juce::Justification::centredLeft);
    }

    // Pitch labels only (no keyboard): note names on every C, drum names on the drum pads.
    // A key held on the controller lights up its row label; clicking the gutter still plays the note.
    g.setColour(bg);
    g.fillRect(0, rulerH, keyW - 1, h - rulerH);
    const bool drumTrack = trackIndex < (int) song.tracks.size() && song.tracks[(size_t) trackIndex].instrument == Instrument::drums;
    for (int p = topPitch; p >= 0; --p)
    {
        const float y = yOf(p);
        if (y > h) break;
        if (sequencer.isNoteHeld(p))
        {
            g.setColour(accent);
            g.fillRect(0.0f, y, (float) keyW - 1.0f, (float) rowH - 1.0f);
        }
        g.setColour(sequencer.isNoteHeld(p) ? bg : dim);
        if (drumTrack && p >= drumFirstNote && p < drumFirstNote + drumPads)
        {
            g.setFont(10.0f);
            g.drawText(drumName(drumIndex(p)), 3, (int) y, keyW - 6, rowH, juce::Justification::centredLeft);
        }
        else if (!drumTrack && p % 12 == 0)
        {
            g.setFont(11.0f);
            g.drawText(juce::MidiMessage::getMidiNoteName(p, true, true, 3), 0, (int) y, keyW - 6, rowH, juce::Justification::centredRight);
        }
    }
    g.setColour(gridBar.withAlpha(0.6f));
    g.drawVerticalLine(keyW - 1, (float) rulerH, (float) h);
}

bool PianoRollComponent::onNoteEnd(const Note& n, float x) const
{
    const auto r = noteRect(n);
    const float grab = juce::jlimit(4.0f, 10.0f, r.getWidth() * 0.35f);   // also works on short notes
    return x >= r.getRight() - grab;
}

void PianoRollComponent::mouseMove(const juce::MouseEvent& e)
{
    const int hit = e.x >= keyW && e.y >= rulerH ? hitNote((float) e.x, (float) e.y) : -1;
    if (hit >= 0 && onNoteEnd(clip()->notes[(size_t) hit], (float) e.x))
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);   // drag to change the note's length
    else
        setMouseCursor(juce::MouseCursor::NormalCursor);
}

void PianoRollComponent::nudgeLengths(int direction)
{
    auto* c = clip();
    if (c == nullptr)
        return;
    const double s = snap();
    bool any = false;
    for (int i = 0; i < (int) c->notes.size(); ++i)
    {
        if (!selection.empty() && !selection.count(i))
            continue;
        auto& n = c->notes[(size_t) i];
        if (n.start < -1.0e-9 || n.start >= c->length - 1.0e-9)
            continue;
        const double oldEnd = n.start + n.length;
        const double newLength = juce::jmax(s, n.length + direction * s);
        const double delta = newLength - n.length;
        n.length = newLength;
        if (closeGapToggle.getToggleState() && !selection.empty() && delta != 0.0)
            for (int j = 0; j < (int) c->notes.size(); ++j)
                if (j != i && c->notes[(size_t) j].start >= oldEnd - 1.0e-6)
                    c->notes[(size_t) j].start += delta;
        any = true;
    }
    if (any)
    {
        finishEdit();
        repaint();
    }
}

void PianoRollComponent::seekToX(float x)
{
    const auto* c = clip();
    if (c == nullptr)
        return;
    const double s = snap();
    const double beat = c->start + std::round(beatAt(x) / s) * s;
    sequencer.setPositionBeats(juce::jmax(0.0, beat));
    repaint();
}

void PianoRollComponent::audition(int pitch)
{
    if (onAudition)
    {
        if (auditionPitch >= 0)
            onAudition(auditionPitch, false);
        auditionPitch = pitch;
        onAudition(pitch, true);
    }
}

void PianoRollComponent::mouseDown(const juce::MouseEvent& e)
{
    auto* c = clip();
    if (c == nullptr)
        return;

    if (pickingTemplate)
    {
        pickingTemplate = false;
        const int t = e.x >= keyW && e.y >= rulerH ? hitNote((float) e.x, (float) e.y) : -1;
        if (t >= 0)
            applyTemplateLength(c->notes[(size_t) t].length, closeGapToggle.getToggleState() != e.mods.isAltDown());   // the clicked note's length is used
        repaint();
        return;
    }

    // The position line can be grabbed in the ruler or on the line itself (unless a note is in the way).
    dirty = false;
    if (e.x >= keyW && !sequencer.isRecording())
    {
        const bool nearLine = std::abs((float) e.x - xOf(sequencer.getPositionBeats() - c->start)) <= 5.0f;
        if (e.y < rulerH || (nearLine && hitNote((float) e.x, (float) e.y) < 0))
        {
            drag = Drag::playhead;
            seekToX((float) e.x);
            return;
        }
    }
    if (e.y < rulerH)
        return;
    if (e.x < keyW)
    {
        drag = Drag::key;
        audition(juce::jlimit(0, 127, pitchAt((float) e.y)));
        return;
    }

    const int hit = hitNote((float) e.x, (float) e.y);
    if (hit >= 0)
    {
        if (e.mods.isShiftDown() && selection.count(hit))
        {
            selection.erase(hit);
            drag = Drag::none;
            repaint();
            return;
        }
        if (!selection.count(hit))
        {
            if (!e.mods.isShiftDown())
                selection.clear();
            selection.insert(hit);
        }

        original.clear();
        others.clear();
        for (int i : selection)
            original.emplace_back(i, c->notes[(size_t) i]);
        for (int i = 0; i < (int) c->notes.size(); ++i)
            if (!selection.count(i) && !outsideClip(c->notes[(size_t) i], *c))
                others.emplace_back(i, c->notes[(size_t) i]);

        drag = onNoteEnd(c->notes[(size_t) hit], (float) e.x) ? Drag::resize : Drag::move;
        downBeat = beatAt((float) e.x);
        downPitch = lastPitch = pitchAt((float) e.y);
        if (drag == Drag::move)
            audition(c->notes[(size_t) hit].pitch);
    }
    else
    {
        if (!e.mods.isShiftDown())
            selection.clear();
        drag = Drag::rubber;
        rubberStart = rubberEnd = e.position;
    }
    repaint();
}

void PianoRollComponent::mouseDrag(const juce::MouseEvent& e)
{
    auto* c = clip();
    if (c == nullptr)
        return;

    if (drag == Drag::playhead)
    {
        seekToX((float) e.x);
        return;
    }
    if (drag == Drag::move || drag == Drag::resize)
    {
        const double s = snap();
        double dBeat = std::round((beatAt((float) e.x) - downBeat) / s) * s;
        int dPitch = pitchAt((float) e.y) - downPitch;

        if (drag == Drag::move)
        {
            double minStart = 1e9;
            int minPitch = 127, maxPitch = 0;
            for (auto& [i, n] : original)
            {
                minStart = juce::jmin(minStart, n.start);
                minPitch = juce::jmin(minPitch, n.pitch);
                maxPitch = juce::jmax(maxPitch, n.pitch);
            }
            dBeat = juce::jmax(dBeat, -minStart);
            dPitch = juce::jlimit(-minPitch, 127 - maxPitch, dPitch);

            // Ripple: notes after the last selected one follow along (Alt inverts the setting).
            const bool ripple = closeGapToggle.getToggleState() != e.mods.isAltDown();
            double lastSel = -1e9;
            for (auto& [i, n] : original)
                lastSel = juce::jmax(lastSel, n.start);
            for (auto& [i, n] : others)
            {
                auto& target = c->notes[(size_t) i];
                target = n;
                if (ripple && n.start > lastSel + 1.0e-6)
                    target.start = n.start + dBeat;
            }

            for (auto& [i, n] : original)
            {
                auto& target = c->notes[(size_t) i];
                target = n;
                target.start = n.start + dBeat;
                target.pitch = n.pitch + dPitch;
            }
            if (!original.empty() && original.front().second.pitch + dPitch != lastPitch)
            {
                lastPitch = original.front().second.pitch + dPitch;
                audition(lastPitch);
            }
        }
        else
        {
            const bool ripple = closeGapToggle.getToggleState() != e.mods.isAltDown();
            const Note* last = nullptr;   // the selected note that starts last decides how far the rest moves
            for (auto& [i, n] : original)
            {
                auto& target = c->notes[(size_t) i];
                target = n;
                target.length = juce::jmax(s, n.length + dBeat);
                if (last == nullptr || n.start > last->start)
                    last = &n;
            }
            for (auto& [i, n] : others)
            {
                auto& target = c->notes[(size_t) i];
                target = n;
                if (ripple && last != nullptr && n.start >= last->start + last->length - 1.0e-6)
                    target.start = n.start + (juce::jmax(s, last->length + dBeat) - last->length);
            }
        }
        dirty = true;
    }
    else if (drag == Drag::rubber)
    {
        rubberEnd = e.position;
        const auto rr = juce::Rectangle<float>(rubberStart, rubberEnd);
        if (!e.mods.isShiftDown())
            selection.clear();
        for (int i = 0; i < (int) c->notes.size(); ++i)
            if (!outsideClip(c->notes[(size_t) i], *c) && noteRect(c->notes[(size_t) i]).intersects(rr))
                selection.insert(i);
    }
    repaint();
}

void PianoRollComponent::mouseUp(const juce::MouseEvent&)
{
    if (onAudition && auditionPitch >= 0)
        onAudition(auditionPitch, false);
    auditionPitch = -1;

    if (dirty)
        finishEdit();
    dirty = false;
    drag = Drag::none;
    repaint();
}

void PianoRollComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    auto* c = clip();
    if (c == nullptr || e.x < keyW || e.y < rulerH)
        return;

    const int hit = hitNote((float) e.x, (float) e.y);
    if (hit >= 0)
    {
        removeNotes({ hit });
        selection.clear();
    }
    else
    {
        Note n;
        n.start = juce::jmax(0.0, std::floor(beatAt((float) e.x) / snap()) * snap());
        n.length = snap();
        n.pitch = juce::jlimit(0, 127, pitchAt((float) e.y));
        n.velocity = 0.8f;
        c->notes.push_back(n);
        selection = { (int) c->notes.size() - 1 };
        audition(n.pitch);
        juce::Timer::callAfterDelay(180, [this, p = n.pitch]
        {
            if (onAudition) onAudition(p, false);
            auditionPitch = -1;
        });
    }
    finishEdit();
    repaint();
}

void PianoRollComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCtrlDown() && e.mods.isShiftDown())
        zoomYBy(wheel.deltaY > 0 ? 1.15 : 1.0 / 1.15);                          // taller / shorter rows
    else if (e.mods.isCtrlDown())
        zoomXAt(1.0 + wheel.deltaY * 0.8, (float) e.x);                         // time zoom around the mouse
    else if (e.mods.isShiftDown() || wheel.deltaX != 0.0f)
    {
        const float d = wheel.deltaX != 0.0f ? -wheel.deltaX : wheel.deltaY;     // scroll in time
        if (clip() != nullptr)
            viewStart -= d * 6.0 * 40.0 / ppb();
        clampView();
        repaint();
    }
    else
    {
        topPitch += (int) std::round(wheel.deltaY * 6.0f);
        clampView();
        repaint();
    }
}

void PianoRollComponent::finishEdit()
{
    if (auto* c = clip())
    {
        double end = 0.0;
        for (auto& n : c->notes)
            if (n.start >= -1.0e-9 && n.start < c->length - 1.0e-9)   // notes hidden outside the clip do not grow it
                end = juce::jmax(end, n.start + n.length);
        c->length = juce::jmax(c->length, std::ceil(end / 4.0) * 4.0);   // clips grow in whole bars
    }
    if (onChanged)
        onChanged();
}

void PianoRollComponent::removeNotes(std::vector<int> indices)
{
    auto* c = clip();
    if (c == nullptr) return;
    std::sort(indices.begin(), indices.end());
    std::vector<Note> removed;
    for (auto it = indices.rbegin(); it != indices.rend(); ++it)
    {
        removed.push_back(c->notes[(size_t) *it]);
        c->notes.erase(c->notes.begin() + *it);
    }
    const bool alt = juce::ModifierKeys::currentModifiers.isAltDown();   // Alt inverts the Ripple setting
    if (closeGapToggle.getToggleState() != alt)
    {
        closeGapsAfter(removed);
        return;
    }
    if (askedAboutGap || closeGapToggle.getToggleState() || alt)   // Alt = delete without ripple, no question
        return;
    askedAboutGap = true;
    juce::MessageManager::callAsync([this, removed]
    {
        juce::Component::SafePointer<PianoRollComponent> safe(this);
        juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                         .withIconType(juce::MessageBoxIconType::QuestionIcon)
                                         .withTitle("Close the gap?")
                                         .withMessage("Move later notes back?\nAlways: tick \"Ripple\" above.")
                                         .withButton("Yes")
                                         .withButton("No"),
                                     [safe, removed](int result)
                                     {
                                         if (safe == nullptr || result != 1)
                                             return;
                                         safe->closeGapToggle.setToggleState(true, juce::dontSendNotification);   // Yes also switches the setting on
                                         safe->closeGapsAfter(removed);
                                         safe->finishEdit();
                                         safe->repaint();
                                     });
    });
}

void PianoRollComponent::closeGapsAfter(std::vector<Note> removed)
{
    auto* c = clip();
    if (c == nullptr) return;
    std::sort(removed.begin(), removed.end(), [](const Note& a, const Note& b) { return a.start > b.start; });
    for (const auto& d : removed)
    {
        // Later notes move back by the deleted note's length plus the pause up to the next note.
        double next = 1.0e18;
        for (const auto& n : c->notes)
            if (n.start >= d.start + d.length - 1.0e-6)
                next = juce::jmin(next, n.start);
        if (next > 1.0e17)
            continue;
        const double shift = next - d.start;
        for (auto& n : c->notes)
            if (n.start >= d.start + d.length - 1.0e-6)
                n.start = juce::jmax(d.start, n.start - shift);
    }
}

void PianoRollComponent::deleteSelected()
{
    auto* c = clip();
    if (c == nullptr) return;
    removeNotes(std::vector<int>(selection.begin(), selection.end()));
    selection.clear();
    finishEdit();
    repaint();
}

void PianoRollComponent::quantize()
{
    auto* c = clip();
    if (c == nullptr) return;
    const double s = snap();
    for (int i = 0; i < (int) c->notes.size(); ++i)
    {
        if (!selection.empty() && !selection.count(i))
            continue;
        auto& n = c->notes[(size_t) i];
        n.start = juce::jmax(0.0, std::round(n.start / s) * s);
        n.length = juce::jmax(s, std::round(n.length / s) * s);
    }
    finishEdit();
    repaint();
}

// Keeps the first note (or chord) where it is and every note's length; each following note or chord
// starts exactly one snap step after the previous one has ended. Notes that start together stay together.
void PianoRollComponent::evenGaps()
{
    auto* c = clip();
    if (c == nullptr || c->notes.empty())
        return;

    std::vector<int> order;
    for (int i = 0; i < (int) c->notes.size(); ++i)
        if (selection.empty() || selection.count(i))
            order.push_back(i);
    if (order.size() < 2)
        return;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return c->notes[(size_t) a].start < c->notes[(size_t) b].start; });

    const double gap = snap();
    auto notes = c->notes;   // work on a copy so nothing changes if it does not fit
    double prevEnd = 0.0, maxEnd = 0.0;
    size_t k = 0;
    bool first = true;
    while (k < order.size())
    {
        const double groupStart = notes[(size_t) order[k]].start;
        size_t j = k;
        double groupEnd = 0.0;
        const double newStart = first ? groupStart : prevEnd + gap;
        while (j < order.size() && std::abs(notes[(size_t) order[j]].start - groupStart) < 1.0e-6)
        {
            auto& n = notes[(size_t) order[j]];
            n.start = newStart + (n.start - groupStart);
            groupEnd = std::max(groupEnd, n.start + n.length);
            ++j;
        }
        prevEnd = groupEnd;
        maxEnd = std::max(maxEnd, groupEnd);
        first = false;
        k = j;
    }

    // Make room: grow the clip to whole bars if the notes now run past its end (but not into the next clip).
    const bool looped = c->patternLength > 0.0;
    double limit = looped ? c->patternLength : c->length;
    double newLength = c->length;
    if (maxEnd > limit + 1.0e-9)
    {
        if (looped)
        {
            limit = -1.0;
        }
        else
        {
            const double wantedEnd = c->start + std::ceil(maxEnd / 4.0) * 4.0;
            double s0 = c->start, e0 = wantedEnd;
            clampClipExtent(song.tracks[(size_t) trackIndex].clips, clipIndex, s0, e0);
            newLength = e0 - c->start;
            if (newLength < maxEnd - 1.0e-9)
                limit = -1.0;
        }
        if (limit < 0.0)
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Even gaps",
                                                   "There is not enough room: with these gaps the notes would run past the end of the clip. Make the clip longer (or the snap step smaller) and try again.");
            return;
        }
    }

    c->notes = std::move(notes);
    c->length = newLength;
    selection.clear();
    finishEdit();
    repaint();
}

void PianoRollComponent::equalizeLengths()
{
    auto* c = clip();
    if (c == nullptr || c->notes.empty()) return;
    pickingTemplate = true;   // the next click on a note chooses the template length
    repaint();
}

void PianoRollComponent::applyTemplateLength(double len, bool ripple)
{
    auto* c = clip();
    if (c == nullptr) return;
    std::vector<int> affected;
    for (int i = 0; i < (int) c->notes.size(); ++i)
        if (selection.empty() || selection.count(i))
            affected.push_back(i);
    std::sort(affected.begin(), affected.end(), [&](int a, int b) { return c->notes[(size_t) a].start < c->notes[(size_t) b].start; });
    for (int i : affected)   // earliest first, so each change carries the later notes along
    {
        auto& n = c->notes[(size_t) i];
        const double oldEnd = n.start + n.length, delta = len - n.length;
        n.length = len;
        if (ripple && delta != 0.0)
            for (int j = 0; j < (int) c->notes.size(); ++j)
                if (j != i && c->notes[(size_t) j].start >= oldEnd - 1.0e-6)
                    c->notes[(size_t) j].start += delta;
    }
    finishEdit();
    repaint();
}

bool PianoRollComponent::handleKey(const juce::KeyPress& k)
{
    auto* c = clip();
    if (c == nullptr)
        return false;

    const auto ch = k.getTextCharacter();
    const bool shift = k.getModifiers().isShiftDown();

    if ((k.getKeyCode() == juce::KeyPress::deleteKey || k.getKeyCode() == juce::KeyPress::backspaceKey) && !selection.empty())   // any modifiers (Alt inverts Ripple)
    {
        deleteSelected();
        return true;
    }
    if (ch == '+' || ch == '-' || ch == '0')
    {
        zoomXAt(ch == '+' ? 1.25 : ch == '-' ? 0.8 : 0.0, (float) (keyW + (getWidth() - keyW) / 2));
        if (ch == '0')
            zoomYBy(0.0);
        return true;
    }
    if (ch == 'l' || ch == 'L')
    {
        equalizeLengths();
        return true;
    }
    if (pickingTemplate && k.getKeyCode() == juce::KeyPress::escapeKey)
    {
        pickingTemplate = false;
        repaint();
        return true;
    }
    if (ch == '[' || ch == ']')
    {
        nudgeLengths(ch == ']' ? 1 : -1);
        return true;
    }
    if (ch == 'g' || ch == 'G')
    {
        evenGaps();
        return true;
    }
    if (ch == 'q' || ch == 'Q')
    {
        quantize();
        return true;
    }
    if (k.getModifiers().isCtrlDown() && (ch == 'a' || ch == 'A' || k.getKeyCode() == 'A'))
    {
        selection.clear();
        for (int i = 0; i < (int) c->notes.size(); ++i)
            selection.insert(i);
        repaint();
        return true;
    }

    if (!selection.empty())
    {
        int dPitch = 0;
        double dBeat = 0.0;
        if (k == juce::KeyPress::upKey)         dPitch = shift ? 12 : 1;
        else if (k == juce::KeyPress::downKey)  dPitch = shift ? -12 : -1;
        else if (k == juce::KeyPress::leftKey)  dBeat = -snap();
        else if (k == juce::KeyPress::rightKey) dBeat = snap();
        else return false;

        int minPitch = 127, maxPitch = 0;
        double minStart = 1e9;
        for (int i : selection)
        {
            minPitch = juce::jmin(minPitch, c->notes[(size_t) i].pitch);
            maxPitch = juce::jmax(maxPitch, c->notes[(size_t) i].pitch);
            minStart = juce::jmin(minStart, c->notes[(size_t) i].start);
        }
        dPitch = juce::jlimit(-minPitch, 127 - maxPitch, dPitch);
        dBeat = juce::jmax(dBeat, -minStart);
        for (int i : selection)
        {
            c->notes[(size_t) i].pitch += dPitch;
            c->notes[(size_t) i].start += dBeat;
        }
        if (dPitch != 0 && onAudition)
        {
            const int p = c->notes[(size_t) *selection.begin()].pitch;
            audition(p);
            juce::Timer::callAfterDelay(150, [this, p] { if (onAudition) onAudition(p, false); auditionPitch = -1; });
        }
        finishEdit();
        repaint();
        return true;
    }
    return false;
}
