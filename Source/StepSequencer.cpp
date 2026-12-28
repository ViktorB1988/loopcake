#include "DrumLibrary.h"
#include "StepSequencer.h"
#include "Palette.h"
#include "../engine/DrumKit.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace
{
    const char* gridNames[] = { "1/32", "1/16", "1/8", "1/4" };
    constexpr float defaultVelocity = 0.787f;

    juce::String pitchLabel(int pitch)
    {
        return juce::String(Music::noteNames[Music::pitchClass(pitch)]) + juce::String(pitch / 12 - 1);
    }
}

StepSequencer::StepSequencer(Song& s, Sequencer& q) : song(s), sequencer(q)
{
    for (auto* b : { &lengthButton, &quantizeButton, &clearButton, &barsLess, &barsMore, &closeButton })
    {
        b->setWantsKeyboardFocus(false);
        b->setMouseClickGrabsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }
    lengthButton.setButtonText(juce::String("Grid ") + gridNames[gridIndex]);
    lengthButton.setTooltip("How fine the columns are: 1/32, 1/16, 1/8 or 1/4 note. A new step fills one column");
    lengthButton.onClick = [this]
    {
        const double old = unit();
        gridIndex = (gridIndex + 1) % 4;
        scrollStep = scrollStep * old / unit();   // the same place stays at the left edge
        shownStep = -1;
        hasSel = false;
        lengthButton.setButtonText(juce::String("Grid ") + gridNames[gridIndex]);
        updateScrollBar();
        repaint();
    };
    quantizeButton.setButtonText("Quantize");
    quantizeButton.setTooltip("Move every step exactly onto a column (notes recorded or moved in between get snapped)");
    quantizeButton.onClick = [this]
    {
        auto* c = clip();
        if (c == nullptr || c->notes.empty())
            return;
        const double length = c->patternLength > 0.0 ? c->patternLength : c->length;
        for (auto& n : c->notes)
        {
            n.start = juce::jlimit(0.0, juce::jmax(0.0, length - unit()), std::round(n.start / unit()) * unit());
            n.length = juce::jmax(unit(), std::round(n.length / unit()) * unit());
        }
        // two steps of one pitch must not end up on top of each other: later ones replace the same spot, earlier ones end where the next begins
        std::stable_sort(c->notes.begin(), c->notes.end(), [](const Note& a, const Note& b) { return a.pitch != b.pitch ? a.pitch < b.pitch : a.start < b.start; });
        std::vector<Note> kept;
        for (const auto& n : c->notes)
        {
            if (!kept.empty() && kept.back().pitch == n.pitch)
            {
                if (std::abs(kept.back().start - n.start) < 1.0e-6)
                    continue;   // the same step twice
                kept.back().length = juce::jmin(kept.back().length, n.start - kept.back().start);
            }
            kept.push_back(n);
        }
        c->notes = std::move(kept);
        changed();
        repaint();
    };
    clearButton.setButtonText("Clear");
    clearButton.setTooltip("Remove every step of this clip (Ctrl+Z brings them back)");
    clearButton.onClick = [this]
    {
        if (auto* c = clip(); c != nullptr && !c->notes.empty())
        {
            c->notes.clear();
            changed();
            repaint();
        }
    };
    closeButton.setTooltip("Close");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    barsLess.setButtonText("- bar");
    barsLess.setTooltip("Make the clip one bar shorter");
    barsLess.onClick = [this] { changeBars(-1); };
    barsMore.setButtonText("+ bar");
    barsMore.setTooltip("Make the clip one bar longer");
    barsMore.onClick = [this] { changeBars(+1); };

    hScroll.addListener(this);
    hScroll.setAutoHide(false);
    hScroll.setColour(juce::ScrollBar::thumbColourId, Palette::dim.withAlpha(0.55f));
    addAndMakeVisible(hScroll);
    applyColours();
}

double StepSequencer::newStepLength() const { return unit(); }

void StepSequencer::applyColours()
{
    for (auto* b : { &lengthButton, &quantizeButton, &clearButton, &barsLess, &barsMore, &closeButton })
    {
        b->setComponentID("tool");   // the same outlined look as the piano roll's buttons
        b->setColour(juce::TextButton::textColourOffId, Palette::toolButton);
        b->setColour(juce::TextButton::textColourOnId, Palette::bg);
    }
    hScroll.setColour(juce::ScrollBar::thumbColourId, Palette::dim.withAlpha(0.55f));
    repaint();
}

Clip* StepSequencer::clip()
{
    if (nothing)
        return nullptr;
    if (group.active)
        return &group.merged;
    if (trackIndex < 0 || trackIndex >= (int) song.tracks.size())
        return nullptr;
    auto& clips = song.tracks[(size_t) trackIndex].clips;
    return clipIndex >= 0 && clipIndex < (int) clips.size() ? &clips[(size_t) clipIndex] : nullptr;
}

const Clip* StepSequencer::clip() const
{
    if (nothing)
        return nullptr;
    if (group.active)
        return &group.merged;
    if (trackIndex < 0 || trackIndex >= (int) song.tracks.size())
        return nullptr;
    const auto& clips = song.tracks[(size_t) trackIndex].clips;
    return clipIndex >= 0 && clipIndex < (int) clips.size() ? &clips[(size_t) clipIndex] : nullptr;
}

bool StepSequencer::isDrums() const
{
    return trackIndex >= 0 && trackIndex < (int) song.tracks.size() && song.tracks[(size_t) trackIndex].instrument == Instrument::drums;
}

double StepSequencer::contentBeats() const
{
    if (const auto* c = clip())
        return c->patternLength > 0.0 ? c->patternLength : c->length;
    return song.barBeats();   // no clip yet: the first click makes a one-bar clip
}

void StepSequencer::setGroup(const std::vector<std::pair<int, int>>& members, int mainTrack, int mainClip)
{
    setClip(mainTrack, mainClip);
    if (group.build(song, members, mainTrack, mainClip))
    {
        hasSel = false;
        updateScrollBar();
        repaint();
    }
}

void StepSequencer::reload()
{
    if (group.active)
    {
        const auto members = group.refs;
        const int t = trackIndex, i = clipIndex;
        setGroup(members, t, i);
    }
    else
        setClip(trackIndex, clipIndex);
}

void StepSequencer::setClip(int track, int index)
{
    group.active = false;
    if (track != trackIndex || index != clipIndex)
        hasSel = false;
    trackIndex = track;
    clipIndex = index;
    drag = Drag::none;
    needsCentre = true;
    scrollStep = 0.0;
    repaint();
}

void StepSequencer::buildRows()
{
    rows.clear();
    if (isDrums())
    {
        for (int k = drumPads - 1; k >= 0; --k)   // same order as the piano roll: the highest row on top (the pads can be reordered)
        {
            const int i = drumPadAtSlot(song.tracks[(size_t) trackIndex], k);
            rows.push_back({ drumFirstNote + i, drumLibrary().name(i), true });
        }
        return;
    }
    const int mask = keyMask ? keyMask() : 0;
    std::set<int> pitches;
    for (int p = 36; p <= 96; ++p)
        if (mask == 0 || Music::inMask(mask, p))
            pitches.insert(p);
    if (const auto* c = clip())
        for (const auto& n : c->notes)
            if (n.start >= -1.0e-9 && n.start < contentBeats() - 1.0e-9)
                pitches.insert(n.pitch);   // notes outside the key stay visible and editable
    for (auto it = pitches.rbegin(); it != pitches.rend(); ++it)
        rows.push_back({ *it, pitchLabel(*it), false });
}

int StepSequencer::rowAt(float y) const
{
    const float rel = y - (float) (toolH + rulerH) + scrollY;
    if (rel < 0.0f)
        return -1;
    const int r = (int) (rel / (float) rowH);
    return r < (int) rows.size() ? r : -1;
}

int StepSequencer::stepAt(float x) const
{
    const double s = scrollStep + (x - (float) labelW) / (double) cellW;
    const int st = (int) std::floor(s);
    return st >= 0 && st < numSteps() ? st : -1;
}

int StepSequencer::selectedIndex() const
{
    const auto* c = clip();
    if (!hasSel || c == nullptr)
        return -1;
    for (int i = 0; i < (int) c->notes.size(); ++i)
        if (c->notes[(size_t) i].pitch == selPitch && std::abs(c->notes[(size_t) i].start - selStart) < 1.0e-6)
            return i;
    return -1;
}

bool StepSequencer::deleteSelected()
{
    const int i = selectedIndex();
    if (i < 0)
        return false;
    removeNote(i);
    hasSel = false;
    changed();
    repaint();
    return true;
}

int StepSequencer::findNote(int row, int step) const
{
    const auto* c = clip();
    if (c == nullptr || row < 0 || row >= (int) rows.size())
        return -1;
    const auto& r = rows[(size_t) row];
    const double lo = step * unit() - unit() / 2, hi = step * unit() + unit() / 2;
    auto samePitchAs = [&](const Note& n) { return r.drum ? drumIndex(n.pitch) == drumIndex(r.pitch) : n.pitch == r.pitch; };
    for (int i = 0; i < (int) c->notes.size(); ++i)   // a note that starts in this cell ...
    {
        const auto& n = c->notes[(size_t) i];
        if (samePitchAs(n) && n.start >= lo && n.start < hi)
            return i;
    }
    for (int i = 0; i < (int) c->notes.size(); ++i)   // ... or a longer one that covers it: nothing can be added on top of it
    {
        const auto& n = c->notes[(size_t) i];
        if (samePitchAs(n) && n.start < lo && n.start + n.length > lo + 1.0e-6)
            return i;
    }
    return -1;
}

void StepSequencer::addNote(int row, int step)
{
    if (row < 0 || row >= (int) rows.size() || group.inGap(step * unit()))
        return;
    if (clip() == nullptr)
    {
        if (nothing || !onCreateClip || trackIndex < 0)
            return;
        const int idx = onCreateClip(trackIndex);
        if (idx < 0)
            return;
        clipIndex = idx;
        updateScrollBar();
    }
    auto* c = clip();
    if (c == nullptr)
        return;
    Note n;
    n.start = step * unit();
    n.length = juce::jmin(unit(), contentBeats() - n.start);
    n.pitch = rows[(size_t) row].pitch;
    for (const auto& o : c->notes)   // does not run into the next note of the same pitch
        if (o.pitch == n.pitch && o.start > n.start + 1.0e-6)
            n.length = juce::jmin(n.length, o.start - n.start);
    n.velocity = defaultVelocity;
    c->notes.push_back(n);
    dirtyDuringDrag = true;
}

void StepSequencer::removeNote(int index)
{
    if (auto* c = clip(); c != nullptr && index >= 0 && index < (int) c->notes.size())
    {
        c->notes.erase(c->notes.begin() + index);
        dirtyDuringDrag = true;
    }
}

void StepSequencer::audition(int pitch)
{
    if (!onAudition)
        return;
    onAudition(pitch, true);
    juce::Component::SafePointer<StepSequencer> safe(this);
    juce::Timer::callAfterDelay(170, [safe, pitch] { if (safe != nullptr && safe->onAudition) safe->onAudition(pitch, false); });
}

double StepSequencer::currentStep()
{
    const auto* c = clip();
    const double pos = steady.get(sequencer, song.bpm, latencySeconds ? latencySeconds() : 0.0);
    const double clipStart = c != nullptr ? c->start : std::floor(pos / song.barBeats()) * song.barBeats();
    double rel = pos - clipStart;
    if (c != nullptr && c->patternLength > 0.0 && rel >= 0.0)
        rel = std::fmod(rel, c->patternLength);
    if (rel >= -1.0e-9 && rel <= contentBeats() + 1.0e-9)
        return juce::jmax(0.0, rel / unit());
    return -1.0;
}

bool StepSequencer::arpPlaysClip() const
{
    return trackIndex >= 0 && trackIndex < (int) song.tracks.size() && arpAffects(song.tracks[(size_t) trackIndex], clipIndex);
}

// How brightly this note is lit (0..1). `rel`: the shown step's position in the clip (not used with an arpeggiator).
float StepSequencer::noteLevel(const Note& n, double rel) const
{
    if (noteLooping && !n.looped)
        return 0.0f;
    if (!arpPlaysClip())
        return rel >= 0.0 && rel >= n.start && rel < n.start + n.length ? 1.0f : 0.0f;
    const double fadeBeats = engine::Core::arpFadeSeconds * song.bpm / 60.0;   // (the fade may outlast the note)
    if (!sequencer.isPlaying() || arpBeat < n.start || arpBeat >= n.start + n.length + fadeBeats)
        return 0.0f;
    return sequencer.arpLevel(trackIndex, n.pitch, latencySeconds ? latencySeconds() : 0.0);
}

// Only the old and the new column are repainted, and only when the step changes: cheap and exactly on time.
void StepSequencer::tick()
{
    if (!isShowing())
        return;
    const double hs = currentStep();
    const int step = hs >= 0.0 ? (int) std::floor(hs + 1.0e-6) : -1;
    const bool playing = sequencer.isPlaying();
    if (keepHeadCentred && playing && hs >= 0.0 && !isMouseButtonDown(true))
    {
        const double before = scrollStep;
        scrollStep = std::round((hs - (getWidth() - labelW) * 0.5 / cellW) * cellW) / cellW;   // whole pixels
        updateScrollBar();   // (also keeps it inside the clip)
        if (scrollStep != before)
            repaint();
    }
    const auto grid = gridArea();
    // With an arpeggiator a note lights up when the arpeggiator plays it, which can change between two steps.
    arpBeat = hs * unit();
    juce::uint64 lit = 0;
    if (const auto* c = clip(); c != nullptr && playing && arpPlaysClip())
        for (size_t i = 0; i < c->notes.size(); ++i)
            if (const float level = noteLevel(c->notes[i], -1.0); level > 0.0f)
                lit = lit * 31 + i * 16 + (juce::uint64) (level * 8.0f) + 1;
    if (lit != shownArpNotes)
    {
        shownArpNotes = lit;
        repaint(grid);
    }
    if (step == shownStep && playing == shownPlaying)
        return;
    auto column = [&](int st) { return juce::Rectangle<int>((int) stepX(st) - 1, grid.getY(), cellW + 2, grid.getHeight()); };
    // A note longer than one column lights up as a whole while it sounds, so it is repainted completely (not only the column).
    auto repaintSoundingNotes = [&](int st)
    {
        const auto* c = clip();
        if (c == nullptr || st < 0)
            return;
        const double rel = st * unit();
        for (const auto& n : c->notes)
            if (rel >= n.start - 1.0e-9 && rel < n.start + n.length - 1.0e-9)
                repaint((int) stepX(n.start / unit()) - 1, grid.getY(), (int) (n.length / unit() * cellW) + 4, grid.getHeight());
    };
    if (shownStep >= 0 && step != shownStep)
    {
        repaint(column(shownStep));
        repaintSoundingNotes(shownStep);
    }
    shownStep = step;
    shownPlaying = playing;
    if (step >= 0)
    {
        repaint(column(step));
        repaintSoundingNotes(step);
    }
}

void StepSequencer::seekFromX(float x)
{
    const auto* c = clip();
    const double clipStart = c != nullptr ? c->start : std::floor(sequencer.getPositionBeats() / song.barBeats()) * song.barBeats();
    const double step = juce::jlimit(0.0, (double) numSteps(), std::round(scrollStep + (x - (float) labelW) / (double) cellW));
    const double beat = clipStart + step * unit();
    if (onSeek)
        onSeek(beat);
    else
        sequencer.setPositionBeats(beat);
    repaint();
}

void StepSequencer::changeBars(int delta)
{
    auto* c = clip();
    if (c == nullptr || group.active)
        return;
    const double wanted = juce::jmax(song.barBeats(), c->length + song.barBeats() * delta);
    if (std::abs(wanted - c->length) < 1.0e-9)
        return;
    double s = c->start, e = c->start + wanted;
    clampClipExtent(song.tracks[(size_t) trackIndex].clips, clipIndex, s, e);
    if (e - s < wanted - 1.0e-9)
        return;   // the next clip is in the way
    c->length = wanted;
    changed();
    updateScrollBar();
    repaint();
}

void StepSequencer::resized()
{
    int x = getWidth() - 8;
    for (auto* b : { &closeButton, &barsMore, &barsLess, &clearButton, &lengthButton, &quantizeButton })
    {
        const int w = b == &closeButton ? 22 : b == &lengthButton ? 84 : b == &quantizeButton ? 76 : 62;
        x -= w;
        b->setBounds(x, 3, w, toolH - 6);
        x -= 6;
    }
    hScroll.setBounds(labelW, getHeight() - sbH, juce::jmax(0, getWidth() - labelW), sbH);
    updateScrollBar();
}

void StepSequencer::updateScrollBar()
{
    const double visible = juce::jmax(1.0, (double) (getWidth() - labelW) / cellW);
    const double total = (double) numSteps();
    hScroll.setRangeLimits(0.0, juce::jmax(total, visible));
    scrollStep = juce::jlimit(0.0, juce::jmax(0.0, total - visible), scrollStep);
    hScroll.setCurrentRange(scrollStep, visible, juce::dontSendNotification);
}

void StepSequencer::paint(juce::Graphics& g)
{
    g.fillAll(Palette::rollBg);
    buildRows();
    updateScrollBar();
    if (nothing)
    {
        g.setColour(Palette::dim);
        g.setFont(Palette::fs(14.0f));
        g.drawText("Select a track or a clip to see its steps", getLocalBounds(), juce::Justification::centred);
        return;
    }

    const auto grid = gridArea();
    const int totalRows = (int) rows.size();
    const float contentH = (float) (totalRows * rowH);
    const float viewH = (float) grid.getHeight();
    if (needsCentre && totalRows > 0)
    {
        // Centre on the notes of the clip (or on middle C / the first pads).
        double sum = 0.0;
        int count = 0;
        if (const auto* c = clip())
            for (const auto& n : c->notes)
                for (int r = 0; r < totalRows; ++r)
                    if (rows[(size_t) r].pitch == n.pitch) { sum += r; ++count; break; }
        double centreRow = count > 0 ? sum / count : 0.0;
        if (count == 0 && !isDrums())
            for (int r = 0; r < totalRows; ++r)
                if (rows[(size_t) r].pitch <= 62) { centreRow = r; break; }
        scrollY = (float) (centreRow * rowH + rowH * 0.5 - viewH * 0.5);
        needsCentre = false;
    }
    if (reveal)
        for (int r = 0; r < totalRows; ++r)
            if (isSelectedRow(r))
                scrollY = juce::jlimit((float) ((r + 1) * rowH) - viewH, juce::jmax((float) ((r + 1) * rowH) - viewH, (float) (r * rowH)), scrollY);
    reveal = false;
    scrollY = juce::jlimit(0.0f, juce::jmax(0.0f, contentH - viewH), scrollY);

    const auto* c = clip();
    const int steps = numSteps();
    const double beatsShown = contentBeats();
    const auto accent = Palette::accent;

    // ---- toolbar
    g.setColour(Palette::bg);
    g.fillRect(0, 0, getWidth(), toolH);
    g.setColour(Palette::text);
    g.setFont(juce::Font(juce::FontOptions(Palette::fs(13.0f), juce::Font::bold)));
    juce::String title = "Step sequencer";
    if (trackIndex >= 0 && trackIndex < (int) song.tracks.size())
        title += "  " + juce::String::charToString(0x00b7) + "  " + juce::String(song.tracks[(size_t) trackIndex].name);
    // Title and hint share what the buttons leave free: the hint goes where it has no room.
    const int freeRight = quantizeButton.getX() - 10;
    const int titleW = juce::jlimit(0, juce::jmax(0, freeRight - 12),
                                    juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), title)) + 4);
    if (titleW > 30)
        g.drawText(title, 12, 0, titleW, toolH, juce::Justification::centredLeft);
    const int hintX = 12 + titleW + 12, hintW = freeRight - hintX;
    const auto hint = [&](const juce::String& text)
    {
        if (hintW >= juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text)))
            g.drawText(text, hintX, 0, hintW, toolH, juce::Justification::centredRight);
    };
    if (recording)
    {
        g.setColour(Palette::recording);
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(12.0f), juce::Font::bold)));
        if (hintW > 80)   // (long, and worth showing cut short)
            g.drawText("Recording steps: keys, Space = rest, Backspace = undo step, R = stop", hintX, 0, hintW, toolH, juce::Justification::centredRight);
    }
    else if (c == nullptr)
    {
        g.setColour(Palette::dim);
        g.setFont(Palette::fs(12.0f));
        hint("No clip yet: click a step to start one");
    }
    else if (c->patternLength > 0.0)
    {
        g.setColour(Palette::dim);
        g.setFont(Palette::fs(12.0f));
        hint("looped pattern");
    }

    // ---- ruler (bar numbers) and row labels
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(labelW, toolH, getWidth() - labelW, rulerH);
        g.setColour(Palette::bg);
        g.fillRect(labelW, toolH, getWidth() - labelW, rulerH);
        g.setFont(Palette::fs(10.0f));
        const double clipStart = c != nullptr ? c->start : std::floor(sequencer.getPositionBeats() / song.barBeats()) * song.barBeats();
        for (int st = 0; st < steps; ++st)
        {
            const float x = stepX(st);
            if (x < (float) labelW - 40 || x > (float) getWidth())
                continue;
            const double beat = clipStart + st * unit();
            const bool bar = std::abs(std::fmod(beat, song.barBeats())) < 1.0e-6;
            if (st % perBeat() != 0 && !bar)
                continue;
            // bar.beat numbers (1.1, 1.2, 1.3, 1.4, 2.1 ...)
            const auto barNo = (int) std::floor(beat / song.barBeats() + 1.0e-6);
            const int beatNo = (int) std::floor(beat - barNo * song.barBeats() + 1.0e-6) + 1;
            g.setColour(bar ? Palette::text : Palette::dim);
            g.drawText(juce::String(barNo + 1) + "." + juce::String(beatNo), (int) x + 3, toolH, 30, rulerH, juce::Justification::centredLeft);
        }
    }

    // ---- grid
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(grid);
        for (int r = 0; r < totalRows; ++r)
        {
            const float y = (float) grid.getY() + (float) (r * rowH) - scrollY;
            if (y + rowH < (float) grid.getY() || y > (float) grid.getBottom())
                continue;
            const bool black = !rows[(size_t) r].drum && Music::isBlackKey(rows[(size_t) r].pitch);
            g.setColour(black ? Palette::rowBlack : Palette::rowWhite);
            g.fillRect((float) labelW, y, (float) grid.getWidth(), (float) rowH);
            if (isSelectedRow(r))
            {
                g.setColour(accent.withAlpha(0.14f));
                g.fillRect((float) labelW, y, (float) grid.getWidth(), (float) rowH);
            }
            g.setColour(Palette::rollSub.withAlpha(0.6f));
            g.drawHorizontalLine((int) (y + rowH - 1), (float) labelW, (float) getWidth());
        }
        // beat shading and step lines
        for (int st = 0; st <= steps; ++st)
        {
            const float x = stepX(st);
            if (x < (float) labelW - cellW || x > (float) getWidth())
                continue;
            if ((st / perBeat()) % 2 == 1 && st < steps)
            {
                g.setColour(juce::Colours::white.withAlpha(0.06f));
                g.fillRect(x, (float) grid.getY(), (float) cellW, (float) grid.getHeight());
            }
        }
        for (int st = 0; st <= steps; ++st)
        {
            const float x = stepX(st);
            if (x < (float) labelW - 1 || x > (float) getWidth())
                continue;
            const double beat = (c != nullptr ? c->start : 0.0) + st * unit();
            const bool barLine = c != nullptr ? std::abs(std::fmod(beat, song.barBeats())) < 1.0e-6 : (st % (int) std::lround(song.barBeats() / unit()) == 0);
            g.setColour(barLine ? Palette::rollBar : st % perBeat() == 0 ? Palette::gridBeat : juce::Colours::white.withAlpha(0.07f));
            g.drawVerticalLine((int) x, (float) grid.getY(), (float) grid.getBottom());
        }
        // gaps between the highlighted clips (group editing): shaded, nothing can be added there
        if (group.active)
            for (const auto& gp : group.gaps())
            {
                const float x0 = juce::jmax((float) labelW, stepX(gp.first / unit())), x1 = stepX(gp.second / unit());
                if (x1 > x0)
                {
                    g.setColour(Palette::bg.withAlpha(0.7f));
                    g.fillRect(x0, (float) grid.getY(), x1 - x0, (float) grid.getHeight());
                }
            }

        // end of the pattern
        g.setColour(Palette::dim.withAlpha(0.6f));
        g.drawVerticalLine((int) stepX(steps), (float) grid.getY(), (float) grid.getBottom());

        // playhead column
        const double headStep = shownStep >= 0 ? (double) shownStep : -1.0;
        if (headStep >= 0.0)
        {
            // Only the current column is highlighted (no line); stopped, it shows where the position line is.
            g.setColour((recording ? Palette::recording : accent).withAlpha(recording ? 0.32f : sequencer.isPlaying() ? 0.2f : 0.12f));
            g.fillRect(stepX(shownStep), (float) grid.getY(), (float) cellW, (float) grid.getHeight());
        }

        // steps
        if (c != nullptr)
        {
            const double rel = headStep >= 0.0 ? headStep * unit() : -1.0;
            for (const auto& n : c->notes)
            {
                if (n.start < -1.0e-9 || n.start >= beatsShown - 1.0e-9)
                    continue;
                int row = -1;
                for (int r = 0; r < totalRows; ++r)
                {
                    const auto& rw = rows[(size_t) r];
                    if (rw.drum ? drumIndex(n.pitch) == drumIndex(rw.pitch) : n.pitch == rw.pitch) { row = r; break; }
                }
                if (row < 0)
                    continue;
                const float y = (float) grid.getY() + (float) (row * rowH) - scrollY;
                if (y + rowH < (float) grid.getY() || y > (float) grid.getBottom())
                    continue;
                const float x0 = stepX(n.start / unit());
                const float w = juce::jmax((float) cellW - 4.0f, (float) (n.length / unit() * cellW) - 4.0f);
                const float level = noteLevel(n, rel);
                const auto col = Palette::pitchColour(n.pitch);
                g.setColour(col.withAlpha(0.35f + 0.65f * n.velocity).interpolatedWith(Palette::soundingNote, level));
                const float inset = 2.0f + (1.0f - n.velocity) * 3.0f;   // quieter steps are slimmer
                g.fillRoundedRectangle(x0 + 2.0f, y + inset, w, (float) rowH - 2.0f * inset, 4.0f);
                if (hasSel && n.pitch == selPitch && std::abs(n.start - selStart) < 1.0e-6)
                {
                    g.setColour(Palette::text);
                    g.drawRoundedRectangle(x0 + 1.0f, y + 1.0f, w + 2.0f, (float) rowH - 2.0f, 4.0f, 1.5f);   // highlighted step
                }
            }
        }
    }

    // ---- row labels (drawn over the grid's left edge)
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(0, toolH + rulerH, labelW, grid.getHeight());
        g.setColour(Palette::bg);
        g.fillRect(0, toolH + rulerH, labelW, grid.getHeight());
        g.setFont(Palette::fs(11.5f));
        for (int r = 0; r < totalRows; ++r)
        {
            const float y = (float) grid.getY() + (float) (r * rowH) - scrollY;
            if (y + rowH < (float) grid.getY() || y > (float) grid.getBottom())
                continue;
            if (isSelectedRow(r))
            {
                g.setColour(accent.withAlpha(0.35f));
                g.fillRect(0.0f, y, (float) labelW, (float) rowH);
                g.setColour(accent);
                g.fillRect(0.0f, y, 3.0f, (float) rowH);
            }
            g.setColour(Palette::pitchColour(rows[(size_t) r].pitch));
            g.fillRoundedRectangle(8.0f, y + 6.0f, 8.0f, (float) rowH - 12.0f, 2.0f);
            g.setColour(Palette::text);
            g.drawText(rows[(size_t) r].label, 22, (int) y, labelW - 24, rowH, juce::Justification::centredLeft);
        }
        g.setColour(Palette::edge);
        g.drawVerticalLine(labelW - 1, (float) grid.getY(), (float) grid.getBottom());
    }
}

void StepSequencer::showRow(int pitch)
{
    if (pitch == usedPitch)
        return;
    usedPitch = pitch;
    reveal = true;   // scrolled to when painting, after any centring of the view
    repaint();
}

void StepSequencer::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isMiddleButtonDown())
    {
        panning = true;   // middle mouse button: grab the view and move it around
        panStep = scrollStep;
        panY = scrollY;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }
    buildRows();
    const float x = (float) e.x, y = (float) e.y;
    if (y >= (float) toolH && y < (float) (toolH + rulerH) && x >= (float) labelW)
    {
        drag = Drag::seek;   // the ruler sets the position line (drag to scrub)
        seekFromX(x);
        return;
    }
    if (y < (float) (toolH + rulerH) || y >= (float) (getHeight() - sbH))
        return;

    const int row = rowAt(y);
    if (row >= 0)
    {
        usedPitch = rows[(size_t) row].pitch;
        ++rowUses;
        repaint();
    }
    if (x < (float) labelW)
    {
        if (row >= 0)
        {
            audition(rows[(size_t) row].pitch);   // click a label: hear that pitch / pad
            if (isDrums())
            {
                drag = Drag::reorder;             // ... and drag it up / down to put the pad on another row
                reorderPad = drumIndex(rows[(size_t) row].pitch);
                reorderDownY = (int) y;
                reordering = false;
            }
        }
        return;
    }
    const int step = stepAt(x);
    if (row < 0 || step < 0)
        return;

    dirtyDuringDrag = false;
    lastRow = row;
    lastStep = step;
    const int hit = findNote(row, step);
    if (e.mods.isPopupMenu())
    {
        // Right-click: a menu for the step under the pointer (it never deletes by itself).
        drag = Drag::none;
        if (hit >= 0)
        {
            hasSel = true;
            selPitch = clip()->notes[(size_t) hit].pitch;
            selStart = clip()->notes[(size_t) hit].start;
            showNoteMenu(e);
        }
        repaint();
        return;
    }
    else if (hit >= 0)
    {
        hasSel = true;
        selPitch = clip()->notes[(size_t) hit].pitch;
        selStart = clip()->notes[(size_t) hit].start;
        drag = Drag::move;   // a plain click never deletes a step; dragging moves it (double-click = loudness, right-click = menu)
        moveIndex = hit;
        grabOffset = step - (int) std::lround(clip()->notes[(size_t) hit].start / unit());
        audition(rows[(size_t) row].pitch);
    }
    else
    {
        // A short click on an empty step does nothing: a note is only added when the press is held a moment (then dragging paints more).
        hasSel = false;
        drag = Drag::pending;
        const int serial = ++pressSerial;
        juce::Timer::callAfterDelay(350, [safe = juce::Component::SafePointer<StepSequencer>(this), serial, row, step]
        {
            if (safe == nullptr || safe->pressSerial != serial || safe->drag != Drag::pending || safe->clip() == nullptr)
                return;
            safe->buildRows();
            safe->addNote(row, step);
            if (safe->clip() != nullptr)
                safe->audition(safe->rows[(size_t) row].pitch);
            safe->drag = Drag::add;
            safe->repaint();
        });
    }
    repaint();
}

void StepSequencer::mouseDrag(const juce::MouseEvent& e)
{
    if (panning)
    {
        scrollStep = panStep - (double) e.getDistanceFromDragStartX() / cellW;
        scrollY = panY - (float) e.getDistanceFromDragStartY();
        updateScrollBar();
        repaint();
        return;
    }
    if (drag == Drag::reorder)
    {
        if (reordering || std::abs(e.y - reorderDownY) > 6)
        {
            reordering = true;
            const int row = juce::jlimit(0, drumPads - 1, rowAt((float) e.y) < 0 ? (e.y < toolH + rulerH ? 0 : drumPads - 1) : rowAt((float) e.y));
            auto& tr = song.tracks[(size_t) trackIndex];
            if (moveDrumSlot(tr, drumSlotOfPad(tr, reorderPad), drumPads - 1 - row))
                repaint();
        }
        return;
    }
    if (drag == Drag::seek)
    {
        seekFromX((float) e.x);
        return;
    }
    if (drag == Drag::none || drag == Drag::velocity)
        return;
    if (drag == Drag::pending)
    {
        if (rowAt((float) e.y) != lastRow || stepAt((float) e.x) != lastStep)
            drag = Drag::none;   // the mouse left the step before the long press: nothing is added
        return;
    }
    const int row = rowAt((float) e.y), step = stepAt((float) e.x);
    if (row < 0 || step < 0 || (row == lastRow && step == lastStep))
        return;
    if (drag == Drag::move)
    {
        auto* c = clip();
        if (c == nullptr || moveIndex < 0 || moveIndex >= (int) c->notes.size())
            return;
        auto& n = c->notes[(size_t) moveIndex];
        const int newStep = step - grabOffset;   // the note keeps the spot where it was grabbed
        const double newStart = newStep * unit();
        if (newStep < 0 || newStart >= contentBeats() - 1.0e-6)
            return;
        const int newPitch = rows[(size_t) row].pitch;
        const double newLength = juce::jmin(n.length, contentBeats() - newStart);
        for (int i = 0; i < (int) c->notes.size(); ++i)   // never on top of another note of that pitch
        {
            const auto& o = c->notes[(size_t) i];
            const bool same = rows[(size_t) row].drum ? drumIndex(o.pitch) == drumIndex(newPitch) : o.pitch == newPitch;
            if (i != moveIndex && same && o.start < newStart + newLength - 1.0e-6 && o.start + o.length > newStart + 1.0e-6)
                return;
        }
        n.pitch = newPitch;
        usedPitch = newPitch;
        ++rowUses;
        n.start = newStart;
        selPitch = n.pitch;
        selStart = n.start;
        n.length = newLength;
        if (row != lastRow)
            audition(n.pitch);
        lastRow = row;
        lastStep = step;
        dirtyDuringDrag = true;
        repaint();
        return;
    }
    lastRow = row;
    lastStep = step;
    const int hit = findNote(row, step);
    if (drag == Drag::add && hit < 0)
    {
        usedPitch = rows[(size_t) row].pitch;
        ++rowUses;
        addNote(row, step);
    }
    else if (drag == Drag::erase && hit >= 0)
        removeNote(hit);
    repaint();
}

void StepSequencer::showNoteMenu(const juce::MouseEvent& e)
{
    const int idx = selectedIndex();
    if (idx < 0)
        return;
    const double length = clip()->notes[(size_t) idx].length;
    juce::PopupMenu m;
    m.addItem(1, "Delete\tDel");
    m.addSeparator();
    m.addItem(2, "Soft");
    m.addItem(3, "Normal");
    m.addItem(4, "Loud");
    m.addSeparator();
    for (int parts = 2; parts <= 4; ++parts)
        m.addItem(10 + parts, "Split in " + juce::String(parts) + " parts", length / parts >= 0.124);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(e.getScreenX(), e.getScreenY(), 1, 1)),
                    [safe = juce::Component::SafePointer<StepSequencer>(this)](int id)
                    {
                        if (safe == nullptr || id == 0)
                            return;
                        const int i = safe->selectedIndex();
                        auto* c = safe->clip();
                        if (i < 0 || c == nullptr)
                            return;
                        if (id == 1)
                        {
                            safe->deleteSelected();
                            return;
                        }
                        auto& n = c->notes[(size_t) i];
                        if (id >= 2 && id <= 4)
                            n.velocity = id == 2 ? 0.45f : id == 3 ? defaultVelocity : 1.0f;
                        else if (id >= 12 && id <= 14)
                        {
                            const int parts = id - 10;
                            const Note original = n;
                            const double len = original.length / parts;
                            n.length = len;
                            for (int k = 1; k < parts; ++k)
                            {
                                Note p = original;
                                p.start = original.start + k * len;
                                p.length = len;
                                c->notes.push_back(p);
                            }
                        }
                        safe->changed();
                        safe->repaint();
                    });
}

void StepSequencer::mouseDoubleClick(const juce::MouseEvent& e)
{
    // Double-click a step: cycle its loudness (soft, normal, loud).
    buildRows();
    if (e.mods.isPopupMenu() || (float) e.x < (float) labelW)
        return;
    const int hit = findNote(rowAt((float) e.y), stepAt((float) e.x));
    if (hit < 0)
        return;
    auto& n = clip()->notes[(size_t) hit];
    n.velocity = n.velocity < 0.6f ? defaultVelocity : n.velocity < 0.9f ? 1.0f : 0.45f;
    audition(n.pitch);
    changed();
    repaint();
}

void StepSequencer::mouseUp(const juce::MouseEvent&)
{
    if (panning)
    {
        panning = false;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }
    ++pressSerial;   // (a pending long press is over)
    if (drag == Drag::reorder && reordering)
        changed();   // publishes the new pad order
    if (drag != Drag::none && dirtyDuringDrag)
        changed();
    drag = Drag::none;
    dirtyDuringDrag = false;
    repaint();
}

void StepSequencer::zoomX(double factor, float anchorX)
{
    if (anchorX < 0.0f)
        anchorX = (float) (labelW + (getWidth() - labelW) / 2);
    const double atAnchor = scrollStep + (anchorX - (float) labelW) / (double) cellW;
    cellW = factor <= 0.0 ? 26 : juce::jlimit(8, 90, (int) std::lround(cellW * factor + (factor > 1.0 ? 0.5 : -0.5)));
    scrollStep = atAnchor - (anchorX - (float) labelW) / (double) cellW;   // what is under the mouse stays there
    updateScrollBar();
    shownStep = -1;
    repaint();
}

void StepSequencer::zoomY(double factor)
{
    const int old = rowH;
    rowH = factor <= 0.0 ? 22 : juce::jlimit(12, 48, (int) std::lround(rowH * factor + (factor > 1.0 ? 0.5 : -0.5)));
    scrollY = scrollY * (float) rowH / (float) old;
    repaint();
}

void StepSequencer::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCtrlDown() && e.mods.isShiftDown())
    {
        zoomY(w.deltaY > 0 ? 1.15 : 1.0 / 1.15);                  // taller / shorter rows
        return;
    }
    if (e.mods.isCtrlDown())
    {
        zoomX(1.0 + w.deltaY * 0.8, (float) e.x);                 // time zoom around the mouse
        return;
    }
    if (e.mods.isShiftDown() || std::abs(w.deltaX) > std::abs(w.deltaY))
    {
        const double d = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
        scrollStep -= d * 12.0;
        updateScrollBar();
    }
    else
    {
        scrollY -= w.deltaY * 120.0f;
    }
    repaint();
}
