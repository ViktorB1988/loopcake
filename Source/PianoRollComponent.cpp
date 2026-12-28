#include "DrumLibrary.h"
#include "PianoRollComponent.h"
#include "../engine/SongEdit.h"
#include "../engine/DrumKit.h"
#include "Palette.h"

namespace
{
    const juce::Colour& bg       = Palette::bg;
    const juce::Colour& rollBg   = Palette::rollBg;   // darker than the timeline, so the editor reads as its own panel
    const juce::Colour& rowWhite = Palette::rowWhite;
    const juce::Colour& rowBlack = Palette::rowBlack;
    const juce::Colour& text     = Palette::text;
    const juce::Colour& dim      = Palette::dim;
    const juce::Colour& gridSub  = Palette::rollSub;
    const juce::Colour& gridBeat = Palette::control;
    const juce::Colour& gridBar  = Palette::rollBar;
    const juce::Colour& accent   = Palette::accent;
    const juce::Colour& play     = Palette::playhead;

    using Music::isBlackKey;
}

PianoRollComponent::PianoRollComponent(Song& s, Sequencer& q) : song(s), sequencer(q)
{
    snapButton.setButtonText(juce::String("Snap ") + snapNames[snapIndex]);
    snapButton.setWantsKeyboardFocus(false);
    snapButton.setMouseClickGrabsKeyboardFocus(false);
    snapButton.onClick = [this]
    {
        snapIndex = (snapIndex + 1) % 4;
        snapButton.setButtonText(juce::String("Snap ") + snapNames[snapIndex]);
        repaint();
    };
    addAndMakeVisible(snapButton);

    equalButton.setWantsKeyboardFocus(false);
    equalButton.setMouseClickGrabsKeyboardFocus(false);
    equalButton.setTooltip("Give the selected notes (or all) the length of the earliest one  [L]");
    equalButton.onClick = [this] { equalizeLengths(); };
    addAndMakeVisible(equalButton);

    quantizeNotesButton.setWantsKeyboardFocus(false);
    quantizeNotesButton.setMouseClickGrabsKeyboardFocus(false);
    quantizeNotesButton.setTooltip("Move the selected notes (or all) exactly onto the grid set by Snap  [Q]");
    quantizeNotesButton.onClick = [this] { quantize(); };
    addAndMakeVisible(quantizeNotesButton);

    gapButton.setWantsKeyboardFocus(false);
    gapButton.setMouseClickGrabsKeyboardFocus(false);
    gapButton.setTooltip("Click a gap between two notes: all notes get that same gap, keeping their lengths  [G]");
    gapButton.onClick = [this] { evenGaps(); };
    addAndMakeVisible(gapButton);

    arpButton.setWantsKeyboardFocus(false);
    arpButton.setMouseClickGrabsKeyboardFocus(false);
    arpButton.setTooltip("Arpeggiator of this track on / off (also used when you preview notes here)");
    arpButton.onClick = [this]
    {
        if (onToggleArp)
            onToggleArp(trackIndex);
    };
    addAndMakeVisible(arpButton);

    arpMoreButton.setWantsKeyboardFocus(false);
    arpMoreButton.setMouseClickGrabsKeyboardFocus(false);
    arpMoreButton.setTooltip("Arpeggiator settings (pattern, rate, octaves, gate)");
    arpMoreButton.onClick = [this]
    {
        if (onOpenArp)
            onOpenArp(trackIndex, arpButton.getScreenBounds().getUnion(arpMoreButton.getScreenBounds()));
    };
    addAndMakeVisible(arpMoreButton);

    othersButton.setWantsKeyboardFocus(false);
    othersButton.setMouseClickGrabsKeyboardFocus(false);
    othersButton.setTooltip("What is shown faintly behind the notes to line things up: nothing, the track's other clips, or other clips and other tracks");
    othersButton.onClick = [this] { setContextMode((contextMode + 1) % 3); };
    addAndMakeVisible(othersButton);
    closeButton.setTooltip("Close");
    closeButton.setWantsKeyboardFocus(false);
    closeButton.setMouseClickGrabsKeyboardFocus(false);
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible(closeButton);
    for (auto* b : { &barsLess, &barsMore })
    {
        b->setWantsKeyboardFocus(false);
        b->setMouseClickGrabsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }
    barsLess.setTooltip("Make the clip one bar shorter");
    barsLess.onClick = [this] { changeBars(-1); };
    barsMore.setTooltip("Make the clip one bar longer");
    barsMore.onClick = [this] { changeBars(+1); };
    updateContextButton();

    closeGapToggle.setWantsKeyboardFocus(false);
    closeGapToggle.setMouseClickGrabsKeyboardFocus(false);
    closeGapToggle.setTooltip("Ripple: when you delete, move or lengthen a note, later notes follow. Alt while dragging = opposite.");
    addAndMakeVisible(closeGapToggle);

    applyColours();
    startTimerHz(20);   // watches the Alt key for the Ripple checkbox
    hScroll.addListener(this);
    hScroll.setAutoHide(false);
    addAndMakeVisible(hScroll);
}

double PianoRollComponent::outputDelay() const
{
    return latencySeconds ? juce::jlimit(0.0, 0.3, latencySeconds()) : 0.0;
}

// The position as heard now: the engine renders ahead of the speakers by the output delay.
double PianoRollComponent::heardBeat() const
{
    if (!sequencer.isPlaying())
        return sequencer.getPositionBeats();
    return sequencer.getSmoothPositionBeats() - outputDelay() * song.bpm / 60.0;
}

void PianoRollComponent::updateContextButton()
{
    static const char* names[] = { "Show others: off", "Show other clips", "Show clips + tracks" };
    othersButton.setButtonText(names[contextMode]);
    othersButton.setToggleState(contextMode > 0, juce::dontSendNotification);   // filled while something is shown
}

void PianoRollComponent::applyColours()
{
    // The buttons in the top right are outlined in the tool colour; a switched-on one is filled.
    for (auto* btn : { &snapButton, &quantizeNotesButton, &equalButton, &gapButton, &othersButton, &barsLess, &barsMore, &arpButton, &arpMoreButton, &closeButton })
    {
        btn->setComponentID("tool");   // outlined; filled while switched on
        btn->setColour(juce::TextButton::textColourOffId, Palette::toolButton);
        btn->setColour(juce::TextButton::textColourOnId, bg);
    }
    closeGapToggle.setColour(juce::ToggleButton::textColourId, text);
    hScroll.setColour(juce::ScrollBar::thumbColourId, Palette::gridBeat);
}

Clip* PianoRollComponent::clip()
{
    if (nothing)
        return nullptr;
    if (showBlank)
        return &blank;
    if (group.active)
        return &group.merged;
    if (trackIndex < 0 || trackIndex >= (int) song.tracks.size())
        return nullptr;
    auto& clips = song.tracks[(size_t) trackIndex].clips;
    return clipIndex >= 0 && clipIndex < (int) clips.size() ? &clips[(size_t) clipIndex] : nullptr;
}

bool PianoRollComponent::prepareBlank()
{
    if (nothing || clip() != nullptr || trackIndex < 0 || trackIndex >= (int) song.tracks.size())
        return false;
    blank = Clip();
    blank.length = song.barBeats();
    blank.start = std::floor(sequencer.getPositionBeats() / song.barBeats()) * song.barBeats();
    return true;
}

const Clip* PianoRollComponent::clip() const
{
    if (nothing)
        return nullptr;
    if (showBlank)
        return &blank;
    if (group.active)
        return &group.merged;
    if (trackIndex < 0 || trackIndex >= (int) song.tracks.size())
        return nullptr;
    const auto& clips = song.tracks[(size_t) trackIndex].clips;
    return clipIndex >= 0 && clipIndex < (int) clips.size() ? &clips[(size_t) clipIndex] : nullptr;
}

double PianoRollComponent::ppb() const
{
    const auto* c = clip();
    return c ? juce::jmax(10.0, (getWidth() - keyW() - 12) / (group.active ? group.fitLength : c->length)) * zoomX : 40.0;
}

void PianoRollComponent::setClip(int track, int index)
{
    group.active = false;
    const int oldKeyW = keyW();
    trackIndex = track;
    clipIndex = index;
    selection.clear();
    drag = Drag::none;
    needsCentre = true;
    if (!keepZoomX)
        zoomX = 1.0;
    viewStart = 0.0;
    if (keyW() != oldKeyW)
        resized();
    repaint();
}

void PianoRollComponent::followHead()
{
    const auto* c = clip();
    if (c == nullptr || !sequencer.isPlaying() || isMouseButtonDown(true))
        return;
    const double rel = heardBeat() - c->start;
    if (rel < 0.0 || rel > c->length)
        return;
    const double before = viewStart;
    viewStart = rel - (getWidth() - keyW() - 12) / ppb() * 0.5;
    clampView();
    if (viewStart != before)
    {
        updateScrollBar();
        repaint();
    }
}

void PianoRollComponent::setGroup(const std::vector<std::pair<int, int>>& members, int mainTrack, int mainClip)
{
    setClip(mainTrack, mainClip);
    if (group.build(song, members, mainTrack, mainClip))
    {
        viewStart = 0.0;   // the view starts at the first clip, at the same zoom as for a single clip
        selection.clear();
        needsCentre = true;
        repaint();
    }
}

void PianoRollComponent::stretchClip(double factor)
{
    auto* c = clip();
    if (c == nullptr || group.active || factor <= 0.0)
        return;
    const double bar = song.barBeats();
    const double wanted = juce::jmax(bar, std::ceil(c->length * factor / bar - 1.0e-9) * bar);   // whole bars
    double s = c->start, e = c->start + wanted;
    clampClipExtent(song.tracks[(size_t) trackIndex].clips, clipIndex, s, e);
    if (e - s < wanted - 1.0e-9)
        return;   // the next clip is in the way
    for (auto& n : c->notes)
    {
        n.start *= factor;
        n.length = juce::jmax(1.0 / 64.0, n.length * factor);
    }
    c->length = wanted;
    finishEdit();
    updateScrollBar();
    repaint();
}

void PianoRollComponent::removeBeat(double from)
{
    auto* c = clip();
    if (c == nullptr || group.active)
        return;
    const double len = 1.0, s0 = from, e0 = s0 + len;
    if (c->length < 2.0 * len - 1.0e-9 || s0 < -1.0e-9 || e0 > c->length + 1.0e-9)
        return;
    std::vector<Note> kept;
    for (auto n : c->notes)
    {
        if (n.start >= s0 - 1.0e-9 && n.start < e0 - 1.0e-9)
            continue;   // starts inside the removed beat
        if (n.start >= e0 - 1.0e-9)
            n.start -= len;
        else if (n.start + n.length > s0 + 1.0e-9)
            n.length = s0 - n.start;   // reaches into the removed beat: cut at its start
        kept.push_back(n);
    }
    c->notes = kept;
    c->length -= len;
    selection.clear();
    finishEdit();
    updateScrollBar();
    repaint();
}

void PianoRollComponent::changeBars(int delta)
{
    auto* c = clip();
    if (c == nullptr || group.active)
        return;   // (not while several clips are edited together)
    const double wanted = juce::jmax(song.barBeats(), c->length + song.barBeats() * delta);
    if (std::abs(wanted - c->length) < 1.0e-9)
        return;
    double s = c->start, e = c->start + wanted;
    clampClipExtent(song.tracks[(size_t) trackIndex].clips, clipIndex, s, e);
    if (e - s < wanted - 1.0e-9)
        return;   // the next clip is in the way
    c->length = wanted;
    finishEdit();
    updateScrollBar();
    repaint();
}

void PianoRollComponent::reload()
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

void PianoRollComponent::resized()
{
    closeButton.setBounds(getWidth() - 28, 1, 22, toolH - 3);
    snapButton.setBounds(getWidth() - 124, 1, 90, toolH - 3);
    equalButton.setBounds(getWidth() - 234, 1, 104, toolH - 3);
    gapButton.setBounds(getWidth() - 334, 1, 94, toolH - 3);
    quantizeNotesButton.setBounds(getWidth() - 424, 1, 80, toolH - 3);
    closeGapToggle.setBounds(getWidth() - 520, 1, 96, toolH - 3);
    arpButton.setBounds(getWidth() - 594, 1, 46, toolH - 3);
    arpMoreButton.setBounds(getWidth() - 546, 1, 20, toolH - 3);   // sits right next to ARP like one split button
    othersButton.setBounds(getWidth() - 742, 1, 140, toolH - 3);
    barsMore.setBounds(getWidth() - 812, 1, 62, toolH - 3);
    barsLess.setBounds(getWidth() - 880, 1, 62, toolH - 3);
    hScroll.setBounds(keyW(), getHeight() - sbH, juce::jmax(0, getWidth() - keyW()), sbH);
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
    g.setFont(Palette::fs(10.0f));
    g.drawText("Vel.", 2, top + 2, keyW() - 6, 14, juce::Justification::centredRight);

    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(keyW() - 6, top + 1, w - keyW() + 6, velH - 1);   // a bar at the very start stays fully visible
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

// One long note becomes several shorter ones in a row (same pitch and loudness), so it is played again at every piece.
void PianoRollComponent::splitNotes(int parts)
{
    auto* c = clip();
    if (c == nullptr || selection.empty()) return;
    std::vector<Note> pieces;
    std::vector<Note> kept;
    for (int i = 0; i < (int) c->notes.size(); ++i)
    {
        const auto& n = c->notes[(size_t) i];
        if (!selection.count(i)) { kept.push_back(n); continue; }
        const int count = parts > 0 ? parts : juce::jmax(1, (int) std::lround(n.length / snap()));
        if (count < 2 || n.length < 0.05) { kept.push_back(n); pieces.push_back(n); continue; }   // too short to split
        const double len = n.length / count;
        for (int k = 0; k < count; ++k)
        {
            Note p = n;
            p.start = n.start + k * len;
            p.length = len;
            pieces.push_back(p);
        }
    }
    c->notes = kept;
    selection.clear();
    for (const auto& p : pieces)
    {
        c->notes.push_back(p);
        selection.insert((int) c->notes.size() - 1);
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
        n.looped = false;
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
        growToHold(end);   // the clip grows so the pasted notes are not hidden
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

// A muted note stays where it is but is not played. Several selected notes: if all are muted they come back, otherwise all get muted.
void PianoRollComponent::toggleMute(int hit)
{
    auto* c = clip();
    if (c == nullptr)
        return;
    std::vector<int> targets;
    if (hit >= 0 && !selection.count(hit))
        targets.push_back(hit);
    else
        for (int i : selection)
            targets.push_back(i);
    if (targets.empty() && hit >= 0)
        targets.push_back(hit);
    bool allMuted = !targets.empty();
    for (int i : targets)
        if (i >= 0 && i < (int) c->notes.size() && !c->notes[(size_t) i].muted)
            allMuted = false;
    for (int i : targets)
        if (i >= 0 && i < (int) c->notes.size())
            c->notes[(size_t) i].muted = !allMuted;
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
            n.looped = false;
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
    int tonic = 0;
    bool isMinor = false;
    Music::detectKey(weight, tonic, isMinor);
    const int scale = Music::scaleMask(tonic, isMinor);
    auto next = [&](int from, int lo, int hi) { return Music::nextScaleNote(scale, from, lo, hi); };   // first scale note lo..hi semitones above 'from'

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
            n.looped = false;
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
    if (e.x >= keyW() && e.y >= toolH && e.y < rulerH && !group.active)   // the bar numbers: take a bar out
    {
        const double abs = std::floor(c->start + beatAt((float) e.x) + 1.0e-9);   // the beat under the mouse (song position)
        const double from = abs - c->start;
        const double barLen = song.barBeats();
        const juce::String label = juce::String((int) std::floor(abs / barLen) + 1) + "." + juce::String((int) std::floor(std::fmod(abs, barLen)) + 1);
        highlightBeat = from;
        repaint();
        juce::PopupMenu m;
        m.addItem(21, "Loop starts here");
        m.addItem(22, "Loop ends here");
        m.addItem(23, "Clear loop range", loopFrom >= 0.0 || loopTo >= 0.0);
        m.addSeparator();
        m.addItem(1, "Remove beat " + label + " (later notes move left)", c->length >= 2.0 - 1.0e-9 && from >= -1.0e-9 && from + 1.0 <= c->length + 1.0e-9);
        m.addSeparator();
        m.addItem(11, "Stretch clip x2 (notes twice as long, plays slower)");
        m.addItem(12, "Stretch clip x1.5");
        m.addItem(13, "Shrink clip x0.75");
        m.addItem(14, "Shrink clip x0.5 (notes half as long, plays faster)");
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea({ e.getScreenX(), e.getScreenY(), 1, 1 }),
                        [safe = juce::Component::SafePointer<PianoRollComponent>(this), from, abs](int r)
                        {
                            if (safe == nullptr) return;
                            safe->highlightBeat = -1.0;
                            safe->repaint();
                            if (r == 1) safe->removeBeat(from);
                            else if (r >= 21 && r <= 23) { if (safe->onLoopMark) safe->onLoopMark(abs, r - 21); }
                            else if (r == 11) safe->stretchClip(2.0);
                            else if (r == 12) safe->stretchClip(1.5);
                            else if (r == 13) safe->stretchClip(0.75);
                            else if (r == 14) safe->stretchClip(0.5);
                        });
        return;
    }
    const int hit = e.x >= keyW() && e.y >= rulerH ? hitNote((float) e.x, (float) e.y) : -1;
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
    {
        juce::PopupMenu split;
        split.addItem(70, "In 2 equal parts", !selection.empty());
        split.addItem(71, "In 3 equal parts", !selection.empty());
        split.addItem(72, "In 4 equal parts", !selection.empty());
        split.addItem(73, "In 8 equal parts", !selection.empty());
        split.addItem(74, "At every grid step (" + juce::String(snapNames[snapIndex]) + ")", !selection.empty());
        m.addSubMenu("Split into smaller notes", split, !selection.empty());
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
    {
        bool allMuted = !selection.empty();
        for (int i : selection)
            if (i >= 0 && i < (int) c->notes.size() && !c->notes[(size_t) i].muted)
                allMuted = false;
        m.addItem(80, allMuted ? "Unmute note" : "Mute note", !selection.empty());
        m.addItem(81, selection.size() > 1 ? "Loop selected notes (only they play)" : "Loop selected note (only it plays)",
                  !selection.empty() && !group.active);
        if (noteLooping)
            m.addItem(82, "Stop looping notes");
    }
    m.addSeparator();
    m.addItem(40, "Copy\tCtrl+C", !selection.empty());
    m.addItem(41, "Cut\tCtrl+X", !selection.empty());
    m.addItem(42, "Paste\tCtrl+V", !noteClipboard.empty());
    m.addSeparator();
    m.addItem(3, "Select all", any);
    m.addItem(8, "Select all from the position line onward", any);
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
                            case 8:
                                if (auto* cl = safe->clip())
                                {
                                    const double head = safe->sequencer.getPositionBeats() - cl->start;
                                    safe->selection.clear();
                                    for (int i = 0; i < (int) cl->notes.size(); ++i)
                                        if (cl->notes[(size_t) i].start >= head - 1.0e-6)
                                            safe->selection.insert(i);
                                    safe->repaint();
                                }
                                break;
                            case 4: safe->deleteSelected(); break;
                            case 80: safe->toggleMute(-1); break;
                            case 81:
                                if (safe->onLoopNotes)
                                    safe->onLoopNotes(safe->trackIndex, safe->clipIndex, std::vector<int>(safe->selection.begin(), safe->selection.end()));
                                break;
                            case 82: if (safe->onStopNoteLoop) safe->onStopNoteLoop(); break;
                            case 10: safe->suitableChord(); break;
                            case 70: safe->splitNotes(2); break;
                            case 71: safe->splitNotes(3); break;
                            case 72: safe->splitNotes(4); break;
                            case 73: safe->splitNotes(8); break;
                            case 74: safe->splitNotes(0); break;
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
    if (pickingTemplate || pickingGap)
    {
        repaint(0, 0, getWidth(), toolH);   // the banner and the button pulse
        equalButton.repaint();
        gapButton.repaint();
    }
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
        const double visible = (getWidth() - keyW() - 12) / ppb();
        hScroll.setRangeLimits(-viewPad, c->length + viewPad);
        hScroll.setCurrentRange(viewStart, juce::jmin(visible, c->length + 2 * viewPad), juce::dontSendNotification);
    }
}

void PianoRollComponent::clampView()
{
    topPitch = juce::jlimit(visibleRows() - 1, 127, topPitch);
    if (const auto* c = clip())
    {
        const double visible = (getWidth() - keyW() - 12) / ppb();
        viewStart = juce::jlimit(-viewPad, juce::jmax(-viewPad, c->length + viewPad - visible), viewStart);
    }
}

// Zoom in/out around a point of the time axis (keeps the beat under the mouse in place).
void PianoRollComponent::zoomXAt(double factor, float anchorX)
{
    if (clip() == nullptr)
        return;
    const double anchor = beatAt(anchorX);
    keepZoomX = factor != 0.0;
    zoomX = factor == 0.0 ? 1.0 : juce::jlimit(0.3, 32.0, zoomX * factor);
    viewStart = anchor - (anchorX - keyW()) / ppb();
    clampView();
    repaint();
}

void PianoRollComponent::zoomYBy(double factor)
{
    userRowH = factor != 0.0;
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
        for (auto& n : c->notes) { lo = juce::jmin(lo, dispOf(n.pitch)); hi = juce::jmax(hi, dispOf(n.pitch)); }
        centre = (lo + hi) / 2;
        // Make every note fit: shrink the rows if the notes span more than the panel shows.
        const int avail = juce::jmax(40, getHeight() - rulerH - sbH - velH);
        if (!userRowH)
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
    const bool empty = prepareBlank();
    const juce::ScopedValueSetter<bool> preview(showBlank, empty);
    for (auto* b : std::initializer_list<juce::Button*> { &barsLess, &barsMore, &quantizeNotesButton, &gapButton, &equalButton })
        b->setEnabled(! empty && ! nothing);   // nothing to work on yet
    auto* c = clip();
    if (c == nullptr)
    {
        if (nothing)
        {
            g.setColour(Palette::dim);
            g.setFont(Palette::fs(14.0f));
            g.drawText("Select a track or a clip to see its notes", getLocalBounds(), juce::Justification::centred);
        }
        return;
    }
    updateScrollBar();
    if (needsCentre)
        centreOnNotes();

    const int w = getWidth(), h = getHeight();
    const double scale = ppb();

    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(keyW(), rulerH, w - keyW(), h - rulerH);

        // Rows
        for (int d = topPitch; d >= 0; --d)
        {
            const int p = pitchOfDisp(d);
            const float y = (float) (rulerH + (topPitch - d) * rowH);
            if (y > h) break;
            g.setColour(isBlackKey(p) ? rowBlack : rowWhite);
            g.fillRect((float) keyW(), y, (float) (w - keyW()), (float) rowH);
        }

        // Area before the start of the clip
        if (xOf(0.0) > (float) keyW())
        {
            g.setColour(rollBg.withAlpha(0.6f));
            g.fillRect((float) keyW(), (float) rulerH, xOf(0.0) - (float) keyW(), (float) h);
        }

        // Gaps between the highlighted clips (group editing): shaded, nothing can be added there
        if (group.active)
            for (const auto& gp : group.gaps())
            {
                const float x0 = juce::jmax((float) keyW(), xOf(gp.first)), x1 = xOf(gp.second);
                if (x1 > x0)
                {
                    g.setColour(rollBg.withAlpha(0.7f));
                    g.fillRect(x0, (float) rulerH, x1 - x0, (float) h);
                    g.setColour(gridBar.withAlpha(0.5f));
                    g.drawVerticalLine((int) xOf(gp.first), (float) rulerH, (float) h);
                    g.drawVerticalLine((int) xOf(gp.second), (float) rulerH, (float) h);
                }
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
            const bool bar = beat && std::abs(std::fmod(B, song.barBeats())) < 1e-9;
            g.setColour(bar ? gridBar : beat ? gridBeat : gridSub);
            g.drawVerticalLine((int) xOf(B - c->start), (float) rulerH, (float) h);
        }

        // Song bars: a clip often starts between beats (recording starts at the position line),
        // so the bar lines are placed by song position, not by the clip's own grid.
        g.setColour(gridBar);
        for (double B = std::ceil((c->start - 1e-9) / song.barBeats()) * song.barBeats(); B <= c->start + c->length + 1e-9; B += song.barBeats())
            g.drawVerticalLine((int) xOf(B - c->start), (float) rulerH, (float) h);

        // Notes of the track's other clips, dimmed: they are outside this clip but give the context.
        if (contextMode >= 1 && trackIndex >= 0 && trackIndex < (int) song.tracks.size())
        {
            const auto& others = song.tracks[(size_t) trackIndex].clips;
            for (int oi = 0; oi < (int) others.size(); ++oi)
            {
                if (&others[(size_t) oi] == c)
                    continue;
                if (group.active && std::find(group.refs.begin(), group.refs.end(), std::make_pair(trackIndex, oi)) != group.refs.end())
                    continue;   // a member of the edited group: its notes are shown in full
                forEachClipNote(others[(size_t) oi], [&](double ns, double nlen, const Note& note)
                {
                    const double rel = ns - c->start;
                    const float x0 = xOf(rel), x1 = xOf(rel + nlen);
                    if (x1 < (float) keyW() || x0 > (float) w)
                        return;
                    const float y = yOf(note.pitch) + 1.0f;
                    g.setColour(Palette::pitchColour(note.pitch).withAlpha(0.3f));
                    g.fillRoundedRectangle(x0, y, juce::jmax(3.0f, x1 - x0), (float) rowH - 2.0f, 3.0f);
                });
            }
        }

        // Notes of the other tracks (optional): faint, in their own track colour, behind everything else.
        if (contextMode >= 2)
            for (int t = 0; t < (int) song.tracks.size(); ++t)
            {
                if (t == trackIndex)
                    continue;
                const auto col = Palette::trackColour(effectiveColour(song.tracks[(size_t) t]));
                for (const auto& oc : song.tracks[(size_t) t].clips)
                    forEachClipNote(oc, [&](double ns, double nlen, const Note& note)
                    {
                        const double rel = ns - c->start;
                        const float x0 = xOf(rel), x1 = xOf(rel + nlen);
                        if (x1 < (float) keyW() || x0 > (float) w)
                            return;
                        g.setColour(col.withAlpha(0.28f));
                        g.fillRoundedRectangle(x0, yOf(note.pitch) + 1.0f, juce::jmax(3.0f, x1 - x0), (float) rowH - 2.0f, 3.0f);
                    });
            }

        // Notes
        for (int i = 0; i < (int) c->notes.size(); ++i)
        {
            const auto& note = c->notes[(size_t) i];
            if (outsideClip(note, *c))
                continue;
            const auto r = noteRect(note);
            const bool sel = selection.count(i) > 0;
            const double head = heardBeat() - c->start;
            const bool arp = trackIndex >= 0 && trackIndex < (int) song.tracks.size() && arpAffects(song.tracks[(size_t) trackIndex], clipIndex);
            const double fadeBeats = arp ? engine::Core::arpFadeSeconds * song.bpm / 60.0 : 0.0;
            float level = sequencer.isPlaying() && !(noteLooping && !note.looped)   // (a note silenced by a note loop stays dark)
                                  && head >= note.start && head < note.start + note.length + fadeBeats ? 1.0f : 0.0f;
            if (arp && level > 0.0f)
                level = sequencer.arpLevel(trackIndex, note.pitch, outputDelay());   // lit when the arpeggiator plays it, then fading
            const auto sprinkle = Palette::pitchColour(note.pitch);
            if (trackIndex >= 0 && trackIndex < (int) song.tracks.size() && clipIndex >= 0)
            {
                // Release tail: the sound keeps fading after the note ends (the track's envelope).
                const double endAbs = c->start + note.start + note.length;
                const double tailBeats = noteTailEnd(song, trackIndex, clipIndex, endAbs) - endAbs;
                const float tw = (float) (tailBeats * scale);
                if (tw > 4.0f && tailBeats * 60.0 / song.bpm >= 0.8)   // only long tails (0.8 s or more) are worth showing
                {
                    g.setGradientFill(juce::ColourGradient(sprinkle.withAlpha(0.35f), r.getRight() - 2.0f, 0.0f, sprinkle.withAlpha(0.0f), r.getRight() + tw, 0.0f, false));
                    g.fillRoundedRectangle(r.getRight() - 2.0f, r.getY() + r.getHeight() * 0.22f, tw, r.getHeight() * 0.56f, 3.0f);
                }
            }
            const float corner = juce::jmin(3.0f, juce::jmin(r.getHeight(), r.getWidth()) * 0.5f);   // slightly rounded corners
            if (sel)   // selected: a soft glow and a thick white outline, clearly visible even on light colours
            {
                g.setColour(juce::Colours::white.withAlpha(0.28f));
                g.fillRoundedRectangle(r.expanded(3.0f), corner + 3.0f);
            }
            if (note.muted)   // muted: only an outline, no fill
            {
                g.setColour(sprinkle.withAlpha(0.12f));
                g.fillRoundedRectangle(r, corner);
                g.setColour(sel ? juce::Colours::white : sprinkle.withAlpha(0.6f));
                g.drawRoundedRectangle(r, corner, sel ? 2.0f : 1.0f);
            }
            else
            {
                g.setColour((sel ? sprinkle : sprinkle.withAlpha(0.55f + 0.45f * note.velocity)).interpolatedWith(play, level));
                g.fillRoundedRectangle(r, corner);
                g.setColour(sel ? juce::Colours::white : sprinkle.brighter(0.3f));
                g.drawRoundedRectangle(r, corner, sel ? 2.0f : 1.0f);
            }
        }

        if (!guides.empty())   // snapping lines: a dragged note lines up with the start / end of another note
        {
            g.setColour(juce::Colours::white.withAlpha(0.75f));
            for (double b : guides)
            {
                const float gx = std::floor(xOf(b)) + 0.5f;
                if (gx < (float) keyW() || gx > (float) w)
                    continue;
                const float dash[2] = { 4.0f, 3.0f };
                g.drawDashedLine(juce::Line<float>(gx, (float) rulerH, gx, (float) velTop()), dash, 2, 1.0f);
            }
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
        const double head = heardBeat() - c->start;
        if (xOf(head) >= (float) keyW() && xOf(head) <= (float) w)   // also over the dimmed neighbours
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
    g.fillRect(keyW(), 0, w - keyW(), rulerH);                    // toolbar strip + ruler background
    if (highlightBeat >= 0.0)                                      // the beat whose menu is open
    {
        g.setColour(accent.withAlpha(0.35f));
        g.fillRect(xOf(highlightBeat), (float) toolH, juce::jmax(2.0f, xOf(highlightBeat + 1.0) - xOf(highlightBeat)), (float) (rulerH - toolH));
    }
    g.reduceClipRegion(keyW(), toolH, w - keyW(), rulerH - toolH);
    if (loopFrom >= 0.0 || loopTo >= 0.0)   // the loop range: a bar along the bottom of the ruler
    {
        const double a = (loopFrom >= 0.0 ? loopFrom : loopTo - 1.0) - c->start, b = (loopTo >= 0.0 ? loopTo : loopFrom + 1.0) - c->start;
        const bool both = loopFrom >= 0.0 && loopTo >= 0.0;
        g.setColour(accent.withAlpha(both ? 0.22f : 0.12f));
        g.fillRect(xOf(a), (float) toolH, xOf(b) - xOf(a), (float) (rulerH - toolH));
        g.setColour(accent);
        if (both)
            g.fillRect(xOf(a), (float) rulerH - 4.0f, xOf(b) - xOf(a), 4.0f);
        if (loopFrom >= 0.0)
            g.fillRect(xOf(a), (float) toolH, 2.0f, (float) (rulerH - toolH));
        if (loopTo >= 0.0)
            g.fillRect(xOf(b) - 2.0f, (float) toolH, 2.0f, (float) (rulerH - toolH));
    }
    g.addTransform(juce::AffineTransform::translation(0.0f, (float) toolH));
    g.setFont(Palette::fs(12.0f));
    // Ruler marks and bar numbers follow the song position (whole beats and bars), not the clip's start.
    const double barLen = song.barBeats();
    for (double B = std::ceil(c->start - 1e-9); B <= c->start + c->length + 1e-9; B += 1.0)
    {
        const double r = std::fmod(B, barLen);
        if (r < 1e-9 || r > barLen - 1e-9)
            continue;   // bar starts are drawn below
        g.setColour(gridBeat.brighter(0.4f));
        g.drawVerticalLine((int) xOf(B - c->start), (float) rh - 7.0f, (float) rh);
        if (scale >= 34.0)   // room enough: bar.beat numbers
        {
            const auto bar = (juce::int64) std::floor(B / barLen + 1e-9);
            g.setColour(dim.withAlpha(0.65f));
            g.drawText(juce::String(bar + 1) + "." + juce::String((int) std::floor(B - (double) bar * barLen + 1e-9) + 1),
                       (int) xOf(B - c->start) + 4, 2, 40, 16, juce::Justification::left);
        }
    }
    for (double B = std::ceil((c->start - 1e-9) / barLen) * barLen; B <= c->start + c->length + 1e-9; B += barLen)
    {
        const float x = xOf(B - c->start);
        g.setColour(dim);
        g.drawVerticalLine((int) x, 2.0f, (float) rh);
        g.drawText(juce::String((int) std::round(B / barLen) + 1) + (scale >= 34.0 ? ".1" : ""), (int) x + 4, 2, 40, 16, juce::Justification::left);
    }
    (void) scale;

    // Position line continues through the ruler, with a small handle.
    {
        const double head = heardBeat() - c->start;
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

    equalButton.setToggleState(pickingTemplate, juce::dontSendNotification);   // filled (and pulsing) while it is working
    gapButton.setToggleState(pickingGap, juce::dontSendNotification);
    equalButton.getProperties().set("pulse", pickingTemplate);
    gapButton.getProperties().set("pulse", pickingGap);
    if (pickingGap && gapFirst >= 0 && gapFirst < (int) c->notes.size())   // the first template note is marked
    {
        g.setColour(juce::Colours::white);
        g.drawRoundedRectangle(noteRect(c->notes[(size_t) gapFirst]).expanded(2.0f), 3.0f, 1.8f);
    }
    if (pickingTemplate || pickingGap)
    {
        // A filled banner across the toolbar: impossible to overlook.
        const auto banner = juce::Rectangle<float>(0.0f, 0.0f, (float) barsLess.getX() - 8.0f, (float) toolH).reduced(1.0f);
        const float pulse = 0.5f + 0.5f * std::sin((float) juce::Time::getMillisecondCounterHiRes() * 0.006f);
        g.setColour(Palette::toolButton.brighter(0.12f * pulse));
        g.fillRoundedRectangle(banner, 6.0f);
        g.setColour(bg);
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(13.0f), juce::Font::bold)));
        const auto cap = juce::Rectangle<float>(banner.getRight() - 46.0f, banner.getY() + 3.0f, 38.0f, banner.getHeight() - 6.0f);
        g.drawText(pickingGap ? (gapFirst >= 0 ? "Now click the second note" : "Click two notes: the pause between them is the template gap") : "Choose and click a template note",
                   juce::Rectangle<float>(banner.getX() + 10.0f, banner.getY(), cap.getX() - banner.getX() - 14.0f, banner.getHeight()), juce::Justification::centredLeft);
        g.setColour(bg.withAlpha(0.8f));
        g.drawRoundedRectangle(cap, 4.0f, 1.2f);   // key cap
        g.setFont(Palette::fs(11.0f));
        g.drawText("Esc", cap, juce::Justification::centred);
    }

    // Pitch labels only (no keyboard): note names on every C, drum names on the drum pads.
    // A key held on the controller lights up its row label; clicking the gutter still plays the note.
    g.setColour(rollBg);
    g.fillRect(0, rulerH, keyW() - 1, h - rulerH);
    g.saveState();
    g.reduceClipRegion(0, rulerH, keyW() - 1, velTop() - rulerH);   // nothing in the gutter under the velocity lane
    const bool drumTrack = trackIndex < (int) song.tracks.size() && song.tracks[(size_t) trackIndex].instrument == Instrument::drums;
    for (int d = topPitch; d >= 0; --d)
    {
        const int p = pitchOfDisp(d);
        const float y = (float) (rulerH + (topPitch - d) * rowH);
        if (y > h) break;
        if (sequencer.isNoteHeld(p))
        {
            g.setColour(accent);
            g.fillRect(0.0f, y, (float) keyW() - 1.0f, (float) rowH - 1.0f);
        }
        g.setColour(sequencer.isNoteHeld(p) ? bg : dim);
        if (drumTrack)   // every key plays a pad (they repeat every 16 keys); keys outside the main 36..51 range are shown dimmed
        {
            const bool main = p >= drumFirstNote && p < drumFirstNote + drumPads;
            if (!sequencer.isNoteHeld(p))
            {
                g.setColour(Palette::pitchColour(p).withAlpha(main ? 1.0f : 0.55f));   // the same colour swatch as in the Steps tab
                g.fillRoundedRectangle(8.0f, y + 2.0f, 8.0f, juce::jmax(2.0f, (float) rowH - 5.0f), 2.0f);
            }
            g.setColour(sequencer.isNoteHeld(p) ? bg : main ? Palette::text : Palette::text.withAlpha(0.6f));
            g.setFont(Palette::fs(juce::jlimit(8.0f, 11.0f, (float) rowH)));
            const int pad = juce::jmax(0, (16 - rowH) / 2 + 1);   // small rows: the text box is taller than the row, or JUCE draws nothing
            g.drawText(drumLibrary().name(drumIndex(p)), 22, (int) y - pad, keyW() - 24, rowH + 2 * pad, juce::Justification::centredLeft);
        }
        else if (!drumTrack)   // every key is named; the Cs stand out, to find the octaves
        {
            const bool c4 = p % 12 == 0;
            if (!sequencer.isNoteHeld(p))
                g.setColour(c4 ? Palette::text : dim);
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(juce::jlimit(8.0f, 11.0f, (float) rowH - 1.0f)), c4 ? juce::Font::bold : juce::Font::plain)));
            const int pad = juce::jmax(0, (16 - rowH) / 2 + 1);   // small rows: the text box is taller than the row
            g.drawText(juce::MidiMessage::getMidiNoteName(p, true, true, 3), 0, (int) y - pad, keyW() - 6, rowH + 2 * pad, juce::Justification::centredRight);
        }
    }
    g.restoreState();
    g.setColour(gridBar.withAlpha(0.6f));
    g.drawVerticalLine(keyW() - 1, (float) rulerH, (float) h);
    paintVelocity(g);
    if (empty)
    {
        const auto box = juce::Rectangle<int>(keyW(), rulerH, getWidth() - keyW(), velTop() - rulerH).withSizeKeepingCentre(430, 30);
        g.setColour(rollBg.withAlpha(0.92f));
        g.fillRoundedRectangle(box.toFloat(), 6.0f);
        g.setColour(Palette::dim);
        g.setFont(Palette::fs(13.0f));
        g.drawFittedText("No clip here yet: click to add a note, or press R to record", box.reduced(8, 0), juce::Justification::centred, 1);
    }
}

bool PianoRollComponent::onNoteStart(const Note& n, float x) const
{
    const auto r = noteRect(n);
    const float grab = juce::jlimit(3.0f, 8.0f, r.getWidth() * 0.25f);
    return !onNoteEnd(n, x) && x <= r.getX() + grab;
}

bool PianoRollComponent::onNoteEnd(const Note& n, float x) const
{
    const auto r = noteRect(n);
    const float grab = juce::jlimit(4.0f, 10.0f, r.getWidth() * 0.35f);   // also works on short notes
    return x >= r.getRight() - grab;
}

void PianoRollComponent::updateCursor(int x, int y, bool ctrl)
{
    if (panning)
        return;
    const int hit = x >= keyW() && y >= rulerH && y < velTop() ? hitNote((float) x, (float) y) : -1;
    if (hit >= 0 && ctrl && selection.size() >= 2 && selection.count(hit))
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);   // Ctrl + drag stretches the selected notes in time
    else if (hit >= 0 && (onNoteEnd(clip()->notes[(size_t) hit], (float) x) || onNoteStart(clip()->notes[(size_t) hit], (float) x)))
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);   // drag to change the note's length
    else
        setMouseCursor(juce::MouseCursor::NormalCursor);
}

void PianoRollComponent::mouseMove(const juce::MouseEvent& e)
{
    updateCursor(e.x, e.y, e.mods.isCtrlDown());
}

void PianoRollComponent::modifierKeysChanged(const juce::ModifierKeys& mods)
{
    const auto p = getMouseXYRelative();
    updateCursor(p.x, p.y, mods.isCtrlDown());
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
        // Plays once (short), even while the mouse stays down: long envelopes would otherwise keep sounding.
        const int token = ++auditionToken;
        juce::Component::SafePointer<PianoRollComponent> safe(this);
        juce::Timer::callAfterDelay(200, [safe, pitch, token]
        {
            if (safe != nullptr && safe->auditionToken == token && safe->auditionPitch == pitch)
            {
                if (safe->onAudition) safe->onAudition(pitch, false);
                safe->auditionPitch = -1;
            }
        });
    }
}

void PianoRollComponent::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isMiddleButtonDown())
    {
        // Middle mouse button: grab the view and move it around (sideways and up / down), like in the timeline.
        panning = true;
        middleNote = clip() != nullptr && e.x >= keyW() && e.y >= rulerH ? hitNote((float) e.x, (float) e.y) : -1;   // a click (no drag) on a note mutes it
        panViewStart = viewStart;
        panTopPitch = topPitch;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }
    auto* c = clip();
    if (c == nullptr)
    {
        // The empty grid: the keys on the left play the track, a click into the grid starts a clip with that note.
        double beat = -1.0;
        int pitch = -1;
        if (prepareBlank())
        {
            const juce::ScopedValueSetter<bool> preview(showBlank, true);
            if (e.y >= rulerH && e.y < velTop())
            {
                pitch = juce::jlimit(0, 127, pitchAt((float) e.y));
                if (e.x >= keyW())
                    beat = beatAt((float) e.x);
                else
                    audition(pitch);
            }
        }
        if (beat < 0.0 || beat >= blank.length || e.mods.isPopupMenu() || onCreateClip == nullptr)
            return;
        const int made = onCreateClip(trackIndex);
        if (made < 0)
            return;
        const int top = topPitch;
        setClip(trackIndex, made);
        needsCentre = false;   // the rows stay where the click was
        topPitch = top;
        if (auto* fresh = clip())
        {
            Note n;
            n.start = juce::jmax(0.0, std::floor((fresh->start + beat) / snap() + 1.0e-9) * snap() - fresh->start);
            n.length = snap();
            n.pitch = pitch;
            n.velocity = 0.8f;
            fresh->notes.push_back(n);
            selection = { 0 };
            audition(pitch);
            startedClipMs = juce::Time::getMillisecondCounter();
            finishEdit();
        }
        repaint();
        return;
    }

    if (e.mods.isPopupMenu() && !pickingTemplate && !pickingGap)
    {
        showContextMenu(e);
        return;
    }

    if (e.x >= keyW() && e.y >= velTop() && e.y < velTop() + velH)   // velocity lane
    {
        pickingTemplate = pickingGap = false;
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

    if (pickingGap)
    {
        const int hit = e.x >= keyW() && e.y >= rulerH ? hitNote((float) e.x, (float) e.y) : -1;
        if (hit >= 0)
        {
            // Two notes make the template: the pause between them is the gap.
            if (gapFirst < 0)
                gapFirst = hit;                      // the first one: wait for the second
            else if (hit == gapFirst)
                gapFirst = -1;                       // clicked again: unmark
            else
            {
                auto a = c->notes[(size_t) gapFirst], b = c->notes[(size_t) hit];
                if (b.start < a.start)
                    std::swap(a, b);
                const double gap = b.start - (a.start + a.length);
                pickingGap = false;
                gapFirst = -1;
                if (gap >= -1.0e-6)
                    applyTemplateGap(std::max(0.0, gap));
            }
            repaint();
            return;
        }
        pickingGap = false;
        gapFirst = -1;
        double gap = -1.0;
        if (e.x >= keyW() && e.y >= rulerH)
        {
            // Or click in the pause itself: from the end of everything that started before that point to the start of the next note.
            const double x = beatAt((float) e.x);
            double prevEnd = -1.0, nextStart = 1.0e18;
            for (const auto& n : c->notes)
            {
                if (n.start < x - 1.0e-6)
                    prevEnd = std::max(prevEnd, n.start + n.length);
                else
                    nextStart = std::min(nextStart, n.start);
            }
            if (prevEnd >= 0.0 && nextStart < 1.0e17 && nextStart - prevEnd >= -1.0e-6)
                gap = std::max(0.0, nextStart - prevEnd);
        }
        if (gap >= 0.0)
            applyTemplateGap(gap);
        repaint();
        return;
    }

    if (pickingTemplate)
    {
        pickingTemplate = false;
        const int t = e.x >= keyW() && e.y >= rulerH ? hitNote((float) e.x, (float) e.y) : -1;
        if (t >= 0)
            applyTemplateLength(c->notes[(size_t) t].length, closeGapToggle.getToggleState() != e.mods.isAltDown());   // the clicked note's length is used
        repaint();
        return;
    }

    // The position line can be grabbed in the ruler or on the line itself (unless a note is in the way).
    dirty = false;
    if (e.x >= keyW() && !sequencer.isRecording())
    {
        const bool nearLine = std::abs((float) e.x - xOf(heardBeat() - c->start)) <= 5.0f;
        if (e.y < rulerH || (nearLine && hitNote((float) e.x, (float) e.y) < 0))
        {
            drag = Drag::playhead;
            seekToX((float) e.x);
            return;
        }
    }
    if (e.y < rulerH)
        return;
    if (e.x < keyW())
    {
        drag = Drag::key;
        const int kp = juce::jlimit(0, 127, pitchAt((float) e.y));
        audition(kp);
        reorderPad = isDrumTrack() && kp >= drumFirstNote && kp < drumFirstNote + drumPads ? kp - drumFirstNote : -1;   // dragging a drum label up / down reorders the pads
        reorderDownY = e.y;
        reordering = false;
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

        drag = onNoteEnd(c->notes[(size_t) hit], (float) e.x) ? Drag::resize : onNoteStart(c->notes[(size_t) hit], (float) e.x) ? Drag::resizeStart : Drag::move;
        if (e.mods.isCtrlDown() && selection.size() >= 2)
            drag = Drag::stretch;
        if (drag == Drag::stretch)
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);   // Ctrl + drag: all selected notes move apart / together, their relative gaps stay the same
        dragLen = c->length;
        downBeat = beatAt((float) e.x);
        anchorStart = c->notes[(size_t) hit].start;
        anchorEnd = anchorStart + c->notes[(size_t) hit].length;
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
    if (panning)
    {
        viewStart = panViewStart - e.getDistanceFromDragStartX() / ppb();
        topPitch = panTopPitch + (int) std::lround((double) e.getDistanceFromDragStartY() / rowH);
        clampView();
        repaint();
        return;
    }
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
    if (drag == Drag::stretch)
    {
        // The grabbed note follows the mouse (on the grid) and every start is scaled around a fixed note: the earliest one
        // when you grab a note in the later half (squeeze towards the start), the latest one when you grab one in the
        // earlier half (squeeze towards the end). The relative gaps are kept; lengths do not change.
        double first = 1e9, last = -1e9;
        for (auto& [i, n] : original) { first = juce::jmin(first, n.start); last = juce::jmax(last, n.start); }
        const bool fromEnd = anchorStart < (first + last) * 0.5 - 1.0e-9;
        const double pivot = fromEnd ? last : first;
        const double ref = anchorStart - pivot;
        if (std::abs(ref) > 1.0e-6)
        {
            const double target = snapAbs(anchorStart + (beatAt((float) e.x) - downBeat)) - pivot;
            double factor = juce::jmax(0.05, target / ref);
            // The notes can come closer, but never collapse onto each other (they could not be pulled apart again).
            std::vector<double> starts;
            for (auto& [i, n] : original) starts.push_back(n.start);
            std::sort(starts.begin(), starts.end());
            double minGap = 1e9;
            for (size_t k = 1; k < starts.size(); ++k)
                if (starts[k] - starts[k - 1] > 1.0e-6)
                    minGap = juce::jmin(minGap, starts[k] - starts[k - 1]);
            if (minGap < 1e8)
                factor = juce::jmax(factor, juce::jmin(1.0, snap() / minGap));
            if (fromEnd && last - first > 1.0e-6)
                factor = juce::jmin(factor, pivot / (last - first));          // the first note must stay inside the clip (not before 0)
            else if (!fromEnd && last - first > 1.0e-6)
                factor = juce::jmin(factor, juce::jmax(0.05, (c->length - 0.05 - pivot) / (last - first)));   // and the last one inside
            for (auto& [i, n] : original)
            {
                auto& t = c->notes[(size_t) i];
                t = n;
                t.start = pivot + (n.start - pivot) * factor;
            }
            dirty = true;
        }
        repaint();
        return;
    }
    if (drag == Drag::key && reorderPad >= 0)
    {
        if (reordering || std::abs(e.y - reorderDownY) > 6)
        {
            reordering = true;
            if (onAudition && auditionPitch >= 0) { onAudition(auditionPitch, false); auditionPitch = -1; }
            const int d = topPitch - (int) std::floor((e.y - rulerH) / (float) rowH);
            const int to = juce::jlimit(0, drumPads - 1, d - drumFirstNote);
            if (moveDrumSlot(song.tracks[(size_t) trackIndex], drumSlotOfPad(song.tracks[(size_t) trackIndex], reorderPad), to))
                repaint();
        }
        return;
    }
    if (drag == Drag::resizeStart)
    {
        // The front of the selected notes moves (on the grid); their ends stay where they are.
        const double s = snap();
        double dBeat = snapAbs(anchorStart + (beatAt((float) e.x) - downBeat)) - anchorStart;
        for (auto& [i, n] : original)
        {
            dBeat = juce::jmin(dBeat, n.length - s);   // a note keeps at least one grid step
            dBeat = juce::jmax(dBeat, -n.start);       // and does not start before the clip
        }
        for (auto& [i, n] : original)
        {
            auto& t = c->notes[(size_t) i];
            t = n;
            t.start = n.start + dBeat;
            t.length = n.length - dBeat;
        }
        dirty = true;
        updateGuides(true, false);
        repaint();
        return;
    }
    if (drag == Drag::move || drag == Drag::resize)
    {
        const double s = snap();
        double dBeat = std::round((beatAt((float) e.x) - downBeat) / s) * s;
        int dPitch = dispOf(pitchAt((float) e.y)) - dispOf(downPitch);   // in rows (= semitones, except for reordered drum pads)

        if (drag == Drag::move)
        {
            double minStart = 1e9;
            int minPitch = 127, maxPitch = 0;
            for (auto& [i, n] : original)
            {
                minStart = juce::jmin(minStart, n.start);
                minPitch = juce::jmin(minPitch, dispOf(n.pitch));
                maxPitch = juce::jmax(maxPitch, dispOf(n.pitch));
            }
            dBeat = snapAbs(anchorStart + (beatAt((float) e.x) - downBeat)) - anchorStart;   // the grabbed note lands on a grid line
            dBeat = juce::jmax(dBeat, -minStart);
            if (group.inGap(anchorStart + dBeat))
                return;   // not into the gap between the highlighted clips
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
                target.pitch = pitchOfDisp(dispOf(n.pitch) + dPitch);
            }
            if (!original.empty() && pitchOfDisp(dispOf(original.front().second.pitch) + dPitch) != lastPitch)
            {
                lastPitch = pitchOfDisp(dispOf(original.front().second.pitch) + dPitch);
                audition(lastPitch);
            }
        }
        else
        {
            // The grabbed end lands on a grid line, or on the end of another note close by (also when it was off the grid).
            const double wanted = anchorEnd + (beatAt((float) e.x) - downBeat);
            double end = snapAbs(wanted);
            double near = 7.0 / ppb();
            for (auto& [i, n] : others)
                if (const double other = n.start + n.length; std::abs(other - wanted) < near)
                {
                    near = std::abs(other - wanted);
                    end = other;
                }
            if (end < anchorStart + 0.0625)
                end += s;
            dBeat = end - anchorEnd;
            const bool ripple = closeGapToggle.getToggleState() != e.mods.isAltDown();
            const Note* last = nullptr;   // the selected note that starts last decides how far the rest moves
            for (auto& [i, n] : original)
            {
                auto& target = c->notes[(size_t) i];
                target = n;
                target.length = juce::jmax(0.0625, n.length + dBeat);
                if (last == nullptr || n.start > last->start)
                    last = &n;
            }
            for (auto& [i, n] : others)
            {
                auto& target = c->notes[(size_t) i];
                target = n;
                if (ripple && last != nullptr && n.start >= last->start + last->length - 1.0e-6)
                    target.start = n.start + (juce::jmax(0.0625, last->length + dBeat) - last->length);
            }
        }
        dirty = true;
        updateGuides(drag == Drag::move, true);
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

// Looks for edges (starts and / or ends) of the dragged notes that line up with an edge of a note that is not being dragged.
void PianoRollComponent::updateGuides(bool starts, bool ends)
{
    guides.clear();
    auto* c = clip();
    if (c == nullptr)
        return;
    auto add = [this](double b)
    {
        for (double g : guides)
            if (std::abs(g - b) < 1.0e-6)
                return;
        guides.push_back(b);
    };
    for (int j = 0; j < (int) c->notes.size(); ++j)
    {
        if (selection.count(j) > 0 || outsideClip(c->notes[(size_t) j], *c))
            continue;
        const auto& o = c->notes[(size_t) j];
        for (int i : selection)
        {
            if (i < 0 || i >= (int) c->notes.size())
                continue;
            const auto& n = c->notes[(size_t) i];
            const double ns = n.start, ne = n.start + n.length, os = o.start, oe = o.start + o.length;
            if (starts && (std::abs(ns - os) < 1.0e-6 || std::abs(ns - oe) < 1.0e-6)) add(ns);
            if (ends && (std::abs(ne - os) < 1.0e-6 || std::abs(ne - oe) < 1.0e-6)) add(ne);
        }
    }
}

void PianoRollComponent::mouseUp(const juce::MouseEvent& e)
{
    guides.clear();
    if (panning)
    {
        panning = false;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        if (middleNote >= 0 && e.getDistanceFromDragStart() < 4)
            toggleMute(middleNote);
        middleNote = -1;
        return;
    }
    if (onAudition && auditionPitch >= 0)
        onAudition(auditionPitch, false);
    auditionPitch = -1;

    if (dirty && !group.active && dragLen > 0.0)
    {
        // Notes that were lengthened or pushed (Ripple) past the end of the clip: when the mouse is released the clip gets the bars they need.
        if (auto* c = clip())
        {
            double end = 0.0;
            for (const auto& [i, n0] : original)
                if (i < (int) c->notes.size())
                    end = juce::jmax(end, c->notes[(size_t) i].start + c->notes[(size_t) i].length);
            for (const auto& [i, n0] : others)
                if (i < (int) c->notes.size())
                    end = juce::jmax(end, c->notes[(size_t) i].start + c->notes[(size_t) i].length);
            growToHold(end);
        }
    }
    dragLen = -1.0;
    if (reordering)
        finishEdit();   // publishes the new pad order (one undo step)
    reordering = false;
    reorderPad = -1;
    if (dirty)
        finishEdit();
    dirty = false;
    drag = Drag::none;
    updateCursor(e.x, e.y, e.mods.isCtrlDown());
    repaint();
}

void PianoRollComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (startedClipMs != 0 && juce::Time::getMillisecondCounter() - startedClipMs < 700)
        return;
    auto* c = clip();
    if (c == nullptr || e.x < keyW() || e.y < rulerH || e.y >= velTop())
        return;

    const int hit = hitNote((float) e.x, (float) e.y);
    if (hit < 0 && (beatAt((float) e.x) < 0.0 || beatAt((float) e.x) >= c->length))
        return;   // outside the clip (the dimmed neighbours)
    if (hit < 0 && group.inGap(beatAt((float) e.x)))
        return;   // between the highlighted clips: nothing can be added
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
    const bool empty = prepareBlank();
    const juce::ScopedValueSetter<bool> preview(showBlank, empty);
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

void PianoRollComponent::growToHold(double noteEnd)
{
    if (group.active)   // the temporary clip of several edited clips has no neighbours; commit() and finishEdit() handle the real ones
    {
        std::vector<Clip> alone { group.merged };
        SongEdit::growClip(alone, 0, noteEnd, song.barBeats());
        group.merged.length = alone[0].length;
    }
    else if (clip() != nullptr)
        SongEdit::growClip(song.tracks[(size_t) trackIndex].clips, clipIndex, noteEnd, song.barBeats());
}

void PianoRollComponent::finishEdit()
{
    if (auto* c = clip())
    {
        double end = 0.0;
        for (auto& n : c->notes)
            if (n.start >= -1.0e-9 && n.start < c->length - 1.0e-9)   // notes hidden outside the clip do not grow it
                end = juce::jmax(end, n.start + n.length);
        growToHold(end);
    }
    if (group.active)
    {
        // The merged notes go back to their clips; each clip grows to hold its notes (whole bars).
        group.commit(song);
        for (const auto& r : group.refs)
            if (r.first >= 0 && r.first < (int) song.tracks.size() && r.second < (int) song.tracks[(size_t) r.first].clips.size())
            {
                auto& rc = song.tracks[(size_t) r.first].clips[(size_t) r.second];
                double end = 0.0;
                for (auto& n : rc.notes)
                    if (n.start >= -1.0e-9 && n.start < rc.length - 1.0e-9)
                        end = juce::jmax(end, n.start + n.length);
                SongEdit::growClip(song.tracks[(size_t) r.first].clips, r.second, end, song.barBeats());
            }
        ownEdit = true;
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

void PianoRollComponent::evenGaps()
{
    auto* c = clip();
    if (c == nullptr || c->notes.empty())
        return;
    pickingTemplate = false;
    pickingGap = true;   // the next click chooses the template gap
    gapFirst = -1;
    repaint();
}

// Keeps the first note (or chord) where it is and every note's length; each following note or chord
// starts exactly `gap` after the previous one has ended. Notes that start together stay together.
void PianoRollComponent::applyTemplateGap(double gap)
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
            const double wantedEnd = c->start + std::ceil(maxEnd / song.barBeats()) * song.barBeats();
            double s0 = c->start, e0 = wantedEnd;
            clampClipExtent(song.tracks[(size_t) trackIndex].clips, clipIndex, s0, e0);
            newLength = e0 - c->start;
            if (newLength < maxEnd - 1.0e-9)
                limit = -1.0;
        }
        if (limit < 0.0)
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Even gaps",
                                                   "There is not enough room: with these gaps the notes would run past the end of the clip. Make the clip longer (or the gap smaller) and try again.");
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
    pickingGap = false;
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
        zoomXAt(ch == '+' ? 1.25 : ch == '-' ? 0.8 : 0.0, (float) (keyW() + (getWidth() - keyW()) / 2));
        if (ch == '0')
            zoomYBy(0.0);
        return true;
    }
    if (ch == 'l' || ch == 'L')
    {
        equalizeLengths();
        return true;
    }
    if ((pickingTemplate || pickingGap) && k.getKeyCode() == juce::KeyPress::escapeKey)
    {
        pickingTemplate = pickingGap = false;
        gapFirst = -1;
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
