#include "PianoRollComponent.h"
#include "DrumKit.h"
#include "Palette.h"

namespace
{
    const juce::Colour bg       { 0xff2b1f38 };
    const juce::Colour rollBg   { 0xff1d1428 };   // darker than the timeline, so the editor reads as its own panel
    const juce::Colour rowWhite { 0xff271b34 };
    const juce::Colour rowBlack { 0xff1d1428 };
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

    arpButton.setWantsKeyboardFocus(false);
    arpButton.setMouseClickGrabsKeyboardFocus(false);
    arpButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff473659));
    arpButton.setColour(juce::TextButton::buttonOnColourId, accent);
    arpButton.setColour(juce::TextButton::textColourOffId, text);
    arpButton.setColour(juce::TextButton::textColourOnId, bg);
    arpButton.setTooltip("Arpeggiator of this track (also used when you preview notes here)");
    arpButton.onClick = [this]
    {
        if (onOpenArp)
            onOpenArp(trackIndex, arpButton.getScreenBounds());
    };
    addAndMakeVisible(arpButton);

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
    arpButton.setBounds(getWidth() - 466, 1, 54, toolH - 3);
    hScroll.setBounds(keyW, getHeight() - sbH, juce::jmax(0, getWidth() - keyW), sbH);
    updateScrollBar();
}

static bool outsideClip(const Note& n, const Clip& c);

void PianoRollComponent::paintVelocity(juce::Graphics& g)
{
    auto* c = clip();
    if (c == nullptr) return;
    const int top = velTop(), w = getWidth();
    g.setColour(rollBg);
    g.fillRect(0, top, w, velH);
    g.setColour(gridBar.withAlpha(0.6f));
    g.drawHorizontalLine(top, 0.0f, (float) w);
    g.setColour(dim);
    g.setFont(10.0f);
    g.drawText("Vel.", 2, top + 2, keyW - 6, 14, juce::Justification::centredRight);

    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(keyW - 6, top + 1, w - keyW + 6, velH - 1);   // a bar at the very start stays fully visible
    const float usable = (float) velH - 10.0f;
    for (int i = 0; i < (int) c->notes.size(); ++i)
    {
        const auto& n = c->notes[(size_t) i];
        if (outsideClip(n, *c)) continue;
        const float x = xOf(n.start);
        const float hgt = usable * juce::jlimit(0.0f, 1.0f, n.velocity);
        const auto col = Palette::pitchColour(n.pitch);
        g.setColour(selection.count(i) ? col.brighter(0.4f) : col.withAlpha(0.7f));
        g.fillRect(x, (float) (top + velH - 4) - hgt, 4.0f, hgt);
        g.fillEllipse(x - 2.0f, (float) (top + velH - 4) - hgt - 4.0f, 8.0f, 8.0f);
    }
}

int PianoRollComponent::velocityBarAt(float x) const
{
    auto* c = clip();
    if (c == nullptr) return -1;
    int best = -1;
    float bestD = 7.0f;
    for (int i = 0; i < (int) c->notes.size(); ++i)
    {
        const auto& n = c->notes[(size_t) i];
        if (outsideClip(n, *c)) continue;
        const float d = std::abs(xOf(n.start) + 2.0f - x);
        if (d <= bestD) { bestD = d; best = i; }
    }
    return best;
}

void PianoRollComponent::setVelocityFromY(float y)
{
    auto* c = clip();
    if (c == nullptr || velTarget < 0 || velTarget >= (int) c->notes.size()) return;
    const float usable = (float) velH - 10.0f;
    const float v = juce::jlimit(0.05f, 1.0f, ((float) (velTop() + velH - 4) - y) / usable);
    float orig = v;
    for (auto& [i, n] : original)
        if (i == velTarget) orig = n.velocity;
    const float dv = v - orig;   // the other selected notes move by the same amount
    for (auto& [i, n] : original)
        c->notes[(size_t) i].velocity = juce::jlimit(0.05f, 1.0f, n.velocity + dv);
    if (original.empty())
        c->notes[(size_t) velTarget].velocity = v;
    dirty = true;
    repaint();
}

void PianoRollComponent::rampVelocity(bool crescendo)
{
    auto* c = clip();
    if (c == nullptr || c->notes.empty()) return;
    double lo = 1.0e18, hi = -1.0e18;
    for (int i = 0; i < (int) c->notes.size(); ++i)
        if (selection.empty() || selection.count(i))
        {
            lo = juce::jmin(lo, c->notes[(size_t) i].start);
            hi = juce::jmax(hi, c->notes[(size_t) i].start);
        }
    if (hi < lo) return;
    for (int i = 0; i < (int) c->notes.size(); ++i)
        if (selection.empty() || selection.count(i))
        {
            const double t = hi > lo ? (c->notes[(size_t) i].start - lo) / (hi - lo) : 1.0;
            c->notes[(size_t) i].velocity = (float) (crescendo ? 0.25 + 0.75 * t : 1.0 - 0.75 * t);
        }
    finishEdit();
    repaint();
}

void PianoRollComponent::arpeggiate(int pattern)
{
    auto* c = clip();
    if (c == nullptr || c->notes.empty()) return;

    std::vector<int> candidates;
    for (int i = 0; i < (int) c->notes.size(); ++i)
        if (!outsideClip(c->notes[(size_t) i], *c) && (selection.empty() || selection.count(i)))
            candidates.push_back(i);
    std::sort(candidates.begin(), candidates.end(), [&](int a, int b) { return c->notes[(size_t) a].start < c->notes[(size_t) b].start; });

    std::vector<int> toRemove;
    std::vector<Note> created;
    const double step = snap();
    juce::Random rng;
    for (size_t g = 0; g < candidates.size();)
    {
        size_t e = g + 1;
        while (e < candidates.size() && std::abs(c->notes[(size_t) candidates[e]].start - c->notes[(size_t) candidates[g]].start) < 1.0e-6)
            ++e;
        if (e - g >= 2)   // two or more notes at the same time = a chord
        {
            std::vector<int> pitches;
            double len = 0.0;
            float vel = c->notes[(size_t) candidates[g]].velocity;
            for (size_t k = g; k < e; ++k)
            {
                pitches.push_back(c->notes[(size_t) candidates[k]].pitch);
                len = juce::jmax(len, c->notes[(size_t) candidates[k]].length);
                toRemove.push_back(candidates[k]);
            }
            std::sort(pitches.begin(), pitches.end());
            pitches.erase(std::unique(pitches.begin(), pitches.end()), pitches.end());
            const int size = (int) pitches.size();
            const int steps = juce::jmax(1, (int) std::floor(len / step + 1.0e-6));
            const double start = c->notes[(size_t) candidates[g]].start;
            for (int k = 0; k < steps; ++k)
            {
                const int idx = arpPick(pattern, k, size, rng);
                Note n;
                n.start = start + k * step;
                n.length = step;
                n.pitch = pitches[(size_t) idx];
                n.velocity = vel;
                created.push_back(n);
            }
        }
        g = e;
    }
    if (created.empty()) return;

    std::sort(toRemove.begin(), toRemove.end());
    for (auto it = toRemove.rbegin(); it != toRemove.rend(); ++it)
        c->notes.erase(c->notes.begin() + *it);
    selection.clear();
    for (auto& n : created)
    {
        c->notes.push_back(n);
        selection.insert((int) c->notes.size() - 1);
    }
    finishEdit();
    repaint();
}

void PianoRollComponent::copyNotes(bool cut)
{
    auto* c = clip();
    if (c == nullptr || selection.empty()) return;
    noteClipboard.clear();
    double first = 1.0e18, last = 0.0;
    for (int i : selection)
    {
        first = juce::jmin(first, c->notes[(size_t) i].start);
        last = juce::jmax(last, c->notes[(size_t) i].start + c->notes[(size_t) i].length);
    }
    for (int i : selection)
    {
        Note n = c->notes[(size_t) i];
        n.start -= first;
        noteClipboard.push_back(n);
    }
    copyTrack = trackIndex;
    copyClip = clipIndex;
    copyAbs = c->start + first;
    pasteTrack = pasteClip = -1;
    copyEnd = last;          // pasting puts the notes right behind the copied ones
    lastPasteEnd = -1.0;
    if (cut)
        deleteSelected();
}

void PianoRollComponent::pasteNotes()
{
    auto* c = clip();
    if (c == nullptr || noteClipboard.empty()) return;
    // Same clip: right behind the copied notes, again continues after the previous paste.
    // Another clip or track: at the same song position as the copied notes, again continues after the previous paste.
    const bool foreign = trackIndex != copyTrack || clipIndex != copyClip;
    if (trackIndex != pasteTrack || clipIndex != pasteClip)
        lastPasteEnd = -1.0;
    pasteTrack = trackIndex;
    pasteClip = clipIndex;
    const double at = lastPasteEnd >= 0.0 ? lastPasteEnd : foreign ? juce::jmax(0.0, copyAbs - c->start) : copyEnd;
    {
        double end = at;
        for (const auto& n : noteClipboard)
            end = juce::jmax(end, at + n.start + n.length);
        double s0 = c->start, e0 = c->start + juce::jmax(c->length, std::ceil(end / 4.0) * 4.0);
        clampClipExtent(song.tracks[(size_t) trackIndex].clips, clipIndex, s0, e0);
        c->length = juce::jmax(c->length, e0 - c->start);   // the clip grows (whole bars) so the pasted notes are not hidden
    }
    selection.clear();
    double end = at;
    for (auto n : noteClipboard)
    {
        n.start += at;
        end = juce::jmax(end, n.start + n.length);
        c->notes.push_back(n);
        selection.insert((int) c->notes.size() - 1);
    }
    lastPasteEnd = end;
    finishEdit();
    repaint();
}

void PianoRollComponent::transposeBy(int semitones)
{
    auto* c = clip();
    if (c == nullptr || c->notes.empty()) return;
    int minPitch = 127, maxPitch = 0;
    for (int i = 0; i < (int) c->notes.size(); ++i)
        if (selection.empty() || selection.count(i))
        {
            minPitch = juce::jmin(minPitch, c->notes[(size_t) i].pitch);
            maxPitch = juce::jmax(maxPitch, c->notes[(size_t) i].pitch);
        }
    const int d = juce::jlimit(-minPitch, 127 - maxPitch, semitones);   // never past the ends of the range
    if (d == 0) return;
    for (int i = 0; i < (int) c->notes.size(); ++i)
        if (selection.empty() || selection.count(i))
            c->notes[(size_t) i].pitch += d;
    finishEdit();
    repaint();
}

void PianoRollComponent::addChord(const std::vector<int>& intervals)
{
    auto* c = clip();
    if (c == nullptr || selection.empty()) return;
    const std::vector<int> roots(selection.begin(), selection.end());
    std::set<int> added;
    for (int i : roots)
    {
        const Note base = c->notes[(size_t) i];
        for (int iv : intervals)
        {
            const int p = base.pitch + iv;
            if (iv == 0 || p > 127) continue;
            bool exists = false;
            for (auto& n : c->notes)
                if (n.pitch == p && std::abs(n.start - base.start) < 1.0e-6) exists = true;
            if (exists) continue;
            Note n = base;
            n.pitch = p;
            c->notes.push_back(n);
            added.insert((int) c->notes.size() - 1);
        }
    }
    for (int i : added) selection.insert(i);
    finishEdit();
    repaint();
}

void PianoRollComponent::suitableChord()
{
    auto* c = clip();
    if (c == nullptr || selection.empty()) return;

    // Key detection: the major or minor scale that holds the most note time (tonic weight breaks ties).
    double weight[12] = {};
    for (auto& n : c->notes)
        weight[n.pitch % 12] += juce::jmax(0.1, n.length);
    static const int major[7] = { 0, 2, 4, 5, 7, 9, 11 }, minor[7] = { 0, 2, 3, 5, 7, 8, 10 };
    double best = -1.0;
    bool inScale[12] = {};
    for (int tonic = 0; tonic < 12; ++tonic)
        for (int mode = 0; mode < 2; ++mode)
        {
            bool s[12] = {};
            double score = 0.0;
            for (int k = 0; k < 7; ++k)
                s[(tonic + (mode == 0 ? major[k] : minor[k])) % 12] = true;
            for (int pc = 0; pc < 12; ++pc)
                if (s[pc]) score += weight[pc];
            score += 0.2 * weight[tonic] + (mode == 1 ? 0.05 * weight[tonic] : 0.0);
            if (score > best)
            {
                best = score;
                for (int pc = 0; pc < 12; ++pc) inScale[pc] = s[pc];
            }
        }

    auto next = [&](int from, int lo, int hi)   // first scale note above 'from' that is lo..hi semitones away
    {
        for (int d = lo; d <= hi; ++d)
            if (inScale[(from + d) % 12]) return from + d;
        return -1;
    };

    const std::vector<int> roots(selection.begin(), selection.end());
    std::set<int> added;
    for (int i : roots)
    {
        const Note base = c->notes[(size_t) i];
        int third = next(base.pitch, 3, 4);
        if (third < 0) third = base.pitch + 4;
        int fifth = next(third, 3, 4);
        if (fifth < 0) fifth = third + 3;
        for (int p : { third, fifth })
        {
            if (p > 127) continue;
            bool exists = false;
            for (auto& n : c->notes)
                if (n.pitch == p && std::abs(n.start - base.start) < 1.0e-6) exists = true;
            if (exists) continue;
            Note n = base;
            n.pitch = p;
            c->notes.push_back(n);
            added.insert((int) c->notes.size() - 1);
        }
    }
    for (int i : added) selection.insert(i);
    finishEdit();
    repaint();
}

void PianoRollComponent::showContextMenu(const juce::MouseEvent& e)
{
    auto* c = clip();
    if (c == nullptr) return;
    const int hit = e.x >= keyW && e.y >= rulerH ? hitNote((float) e.x, (float) e.y) : -1;
    if (hit >= 0 && !selection.count(hit))
    {
        selection.clear();
        selection.insert(hit);   // right-click on a note selects it
        repaint();
    }
    const bool any = !c->notes.empty();
    const juce::String scope = selection.empty() ? " (all notes)" : "";
    juce::PopupMenu m;
    m.addItem(1, "Transpose 1 octave up" + scope, any);
    m.addItem(2, "Transpose 1 octave down" + scope, any);
    m.addItem(30, "Crescendo (soft to loud)" + scope, any);
    m.addItem(31, "Decrescendo (loud to soft)" + scope, any);
    m.addSeparator();
    {
        juce::PopupMenu arp;
        for (int k : { 0, 1, 2, 5, 6, 7, 8, 3 })   // all patterns that make sense for a written-out run
            arp.addItem(50 + k, arpPatternName(k), any);
        m.addSubMenu("Arpeggiate chords" + scope, arp, any);
    }
    m.addItem(10, "Create suitable chord (fits the key)", !selection.empty());
    {
        juce::PopupMenu chords;
        static const char* names[] = { "Major", "Minor", "Dominant 7th", "Major 7th", "Minor 7th", "Sus2", "Sus4", "Diminished", "Augmented" };
        for (int k = 0; k < 9; ++k)
            chords.addItem(20 + k, names[k], !selection.empty());
        m.addSubMenu("Create chord", chords, !selection.empty());
    }
    m.addSeparator();
    m.addItem(40, "Copy\tCtrl+C", !selection.empty());
    m.addItem(41, "Cut\tCtrl+X", !selection.empty());
    m.addItem(42, "Paste\tCtrl+V", !noteClipboard.empty());
    m.addSeparator();
    m.addItem(3, "Select all", any);
    m.addItem(4, "Delete", !selection.empty());
    m.addSeparator();
    m.addItem(5, "Quantize" + scope, any);
    m.addItem(6, "Equal length..." + scope, any);
    m.addItem(7, "Even gaps" + scope, any);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(e.getScreenX(), e.getScreenY(), 1, 1)),
                    [safe = juce::Component::SafePointer<PianoRollComponent>(this)](int id)
                    {
                        if (safe == nullptr) return;
                        switch (id)
                        {
                            case 1: safe->transposeBy(12); break;
                            case 2: safe->transposeBy(-12); break;
                            case 3:
                                if (auto* cl = safe->clip())
                                {
                                    safe->selection.clear();
                                    for (int i = 0; i < (int) cl->notes.size(); ++i) safe->selection.insert(i);
                                    safe->repaint();
                                }
                                break;
                            case 4: safe->deleteSelected(); break;
                            case 10: safe->suitableChord(); break;
                            case 50: case 51: case 52: case 53: case 55: case 56: case 57: case 58: safe->arpeggiate(id - 50); break;
                            case 40: safe->copyNotes(false); break;
                            case 41: safe->copyNotes(true); break;
                            case 42: safe->pasteNotes(); break;
                            case 30: safe->rampVelocity(true); break;
                            case 31: safe->rampVelocity(false); break;
                            case 20: case 21: case 22: case 23: case 24: case 25: case 26: case 27: case 28:
                            {
                                static const std::vector<int> types[] = { { 0, 4, 7 }, { 0, 3, 7 }, { 0, 4, 7, 10 }, { 0, 4, 7, 11 }, { 0, 3, 7, 10 },
                                                                          { 0, 2, 7 }, { 0, 5, 7 }, { 0, 3, 6 }, { 0, 4, 8 } };
                                safe->addChord(types[id - 20]);
                                break;
                            }
                            case 5: safe->quantize(); break;
                            case 6: safe->equalizeLengths(); break;
                            case 7: safe->evenGaps(); break;
                            default: break;
                        }
                    });
}

void PianoRollComponent::timerCallback()
{
    if (trackIndex >= 0 && trackIndex < (int) song.tracks.size())
    {
        const bool on = song.tracks[(size_t) trackIndex].arp.on;
        if (arpButton.getToggleState() != on)
            arpButton.setToggleState(on, juce::dontSendNotification);   // lit while the arpeggiator is on
    }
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
        hScroll.setRangeLimits(-viewPad, c->length + viewPad);
        hScroll.setCurrentRange(viewStart, juce::jmin(visible, c->length + 2 * viewPad), juce::dontSendNotification);
    }
}

void PianoRollComponent::clampView()
{
    topPitch = juce::jlimit(visibleRows() - 1, 127, topPitch);
    if (const auto* c = clip())
    {
        const double visible = (getWidth() - keyW - 12) / ppb();
        viewStart = juce::jlimit(-viewPad, juce::jmax(-viewPad, c->length + viewPad - visible), viewStart);
    }
}

// Zoom in/out around a point of the time axis (keeps the beat under the mouse in place).
void PianoRollComponent::zoomXAt(double factor, float anchorX)
{
    if (clip() == nullptr)
        return;
    const double anchor = beatAt(anchorX);
    zoomX = factor == 0.0 ? 1.0 : juce::jlimit(0.3, 32.0, zoomX * factor);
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
        // Make every note fit: shrink the rows if the notes span more than the panel shows.
        const int avail = juce::jmax(40, getHeight() - rulerH - sbH - velH);
        rowH = juce::jlimit(8, 14, avail / juce::jmax(1, hi - lo + 3));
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
    g.fillAll(rollBg);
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

        // Area before the start of the clip
        if (xOf(0.0) > (float) keyW)
        {
            g.setColour(rollBg.withAlpha(0.6f));
            g.fillRect((float) keyW, (float) rulerH, xOf(0.0) - (float) keyW, (float) h);
        }

        // Area after the end of the clip
        g.setColour(rollBg.withAlpha(0.6f));
        g.fillRect(xOf(c->length), (float) rulerH, (float) w, (float) h);

        // Vertical grid
        // The grid follows the song (beat 0), not the clip start, so its lines meet the bar lines exactly.
        const double sub = snap();
        for (auto i = (juce::int64) std::ceil(c->start / sub - 1e-9); (double) i * sub <= c->start + c->length + 1e-9; ++i)
        {
            const double B = (double) i * sub;
            const bool beat = std::abs(B - std::round(B)) < 1e-9;
            const bool bar = beat && (((juce::int64) std::llround(B)) % 4) == 0;
            g.setColour(bar ? gridBar : beat ? gridBeat : gridSub);
            g.drawVerticalLine((int) xOf(B - c->start), (float) rulerH, (float) h);
        }

        // Song bars: a clip often starts between beats (recording starts at the position line),
        // so the bar lines are placed by song position, not by the clip's own grid.
        g.setColour(gridBar);
        for (double B = std::ceil((c->start - 1e-9) / 4.0) * 4.0; B <= c->start + c->length + 1e-9; B += 4.0)
            g.drawVerticalLine((int) xOf(B - c->start), (float) rulerH, (float) h);

        // Notes of the track's other clips, dimmed: they are outside this clip but give the context.
        if (trackIndex >= 0 && trackIndex < (int) song.tracks.size())
        {
            const auto& others = song.tracks[(size_t) trackIndex].clips;
            for (int oi = 0; oi < (int) others.size(); ++oi)
            {
                if (&others[(size_t) oi] == c)
                    continue;
                forEachClipNote(others[(size_t) oi], [&](double ns, double nlen, const Note& note)
                {
                    const double rel = ns - c->start;
                    const float x0 = xOf(rel), x1 = xOf(rel + nlen);
                    if (x1 < (float) keyW || x0 > (float) w)
                        return;
                    const float y = yOf(note.pitch) + 1.0f;
                    g.setColour(Palette::pitchColour(note.pitch).withAlpha(0.3f));
                    g.fillRoundedRectangle(x0, y, juce::jmax(3.0f, x1 - x0), (float) rowH - 2.0f, 3.0f);
                });
            }
        }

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
            const float corner = juce::jmin(3.0f, juce::jmin(r.getHeight(), r.getWidth()) * 0.5f);   // slightly rounded corners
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
    g.setColour(rollBg);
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
        g.drawText("Click the template note  (Esc cancels)", keyW + 8, 0, arpButton.getX() - keyW - 16, toolH, juce::Justification::centredLeft);
    }

    // Pitch labels only (no keyboard): note names on every C, drum names on the drum pads.
    // A key held on the controller lights up its row label; clicking the gutter still plays the note.
    g.setColour(rollBg);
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
    paintVelocity(g);
}

bool PianoRollComponent::onNoteEnd(const Note& n, float x) const
{
    const auto r = noteRect(n);
    const float grab = juce::jlimit(4.0f, 10.0f, r.getWidth() * 0.35f);   // also works on short notes
    return x >= r.getRight() - grab;
}

void PianoRollComponent::mouseMove(const juce::MouseEvent& e)
{
    const int hit = e.x >= keyW && e.y >= rulerH && e.y < velTop() ? hitNote((float) e.x, (float) e.y) : -1;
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

    if (e.mods.isPopupMenu() && !pickingTemplate)
    {
        showContextMenu(e);
        return;
    }

    if (e.x >= keyW && e.y >= velTop() && e.y < velTop() + velH)   // velocity lane
    {
        pickingTemplate = false;
        const int bar = velocityBarAt((float) e.x);
        if (bar >= 0)
        {
            if (!selection.count(bar))
            {
                if (!e.mods.isShiftDown()) selection.clear();
                selection.insert(bar);
            }
            original.clear();
            for (int i : selection)
                original.emplace_back(i, c->notes[(size_t) i]);
            velTarget = bar;
            drag = Drag::velocity;
            dirty = false;
            setVelocityFromY((float) e.y);
        }
        return;
    }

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
        anchorStart = c->notes[(size_t) hit].start;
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
    if (drag == Drag::velocity)
    {
        setVelocityFromY((float) e.y);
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
            dBeat = snapAbs(anchorStart + (beatAt((float) e.x) - downBeat)) - anchorStart;   // the grabbed note lands on a grid line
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
    if (c == nullptr || e.x < keyW || e.y < rulerH || e.y >= velTop())
        return;

    const int hit = hitNote((float) e.x, (float) e.y);
    if (hit < 0 && (beatAt((float) e.x) < 0.0 || beatAt((float) e.x) >= c->length))
        return;   // outside the clip (the dimmed neighbours)
    if (hit >= 0)
    {
        removeNotes({ hit });
        selection.clear();
    }
    else
    {
        Note n;
        n.start = juce::jmax(0.0, std::floor((c->start + beatAt((float) e.x)) / snap() + 1.0e-9) * snap() - c->start);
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
    const bool firstDelete = !askedAboutGap;   // the question is only for the very first deletion, ever
    askedAboutGap = true;
    const bool alt = juce::ModifierKeys::currentModifiers.isAltDown();   // Alt inverts the Ripple setting
    if (closeGapToggle.getToggleState() != alt)
    {
        closeGapsAfter(removed);
        return;
    }
    if (!firstDelete || closeGapToggle.getToggleState() || alt)   // Alt = delete without ripple, no question
        return;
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

double PianoRollComponent::snapAbs(double relBeat) const
{
    const auto* c = clip();
    const double s = snap(), origin = c != nullptr ? c->start : 0.0;
    return std::round((origin + relBeat) / s) * s - origin;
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
        n.start = juce::jmax(0.0, snapAbs(n.start));   // on the song's grid, so it lines up with the bar lines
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
    if (k.getModifiers().isCtrlDown() && (k.getKeyCode() == 'C' || k.getKeyCode() == 'X' || k.getKeyCode() == 'V'))
    {
        // With the piano roll open, copy / cut / paste work on notes (not on clips);
        // without selected notes (copy, cut) or copied notes (paste) the normal clip commands apply.
        if (k.getKeyCode() == 'V' ? noteClipboard.empty() : selection.empty())
            return false;
        if (k.getKeyCode() == 'V')
            pasteNotes();
        else
            copyNotes(k.getKeyCode() == 'X');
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
