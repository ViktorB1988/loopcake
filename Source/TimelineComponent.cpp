#include "TimelineComponent.h"
#include "Palette.h"
#include <algorithm>

namespace
{
    const juce::Colour& bg       = Palette::bg;
    const juce::Colour& laneBg   = Palette::lane;
    const juce::Colour& laneArm  = Palette::laneArmed;
    const juce::Colour& text     = Palette::text;
    const juce::Colour& dim      = Palette::dim;
    const juce::Colour& track    = Palette::control;
    const juce::Colour& gridBeat = Palette::gridBeat;
    const juce::Colour& gridSub  = Palette::gridSub;
    const juce::Colour& gridBar  = Palette::gridBar;
    const juce::Colour& accent   = Palette::accent;
    const juce::Colour& play     = Palette::playhead;
    const juce::Colour& rec      = Palette::alert;
    const juce::Colour& muted    = Palette::amber;

    // How strongly the parts of one clip are drawn. All the rules for muted, highlighted, dimmed and
    // being-dragged clips live here, so the fill, outline, title bar and notes always agree.
    struct ClipStyle
    {
        float fill, outline, titleBar, titleText, notes, decoration;

        ClipStyle(bool selected, bool muted, bool lit, bool beingMoved)
        {
            const float moved = beingMoved ? 0.4f : 1.0f;
            const float muteFade = muted ? 0.4f : 1.0f;
            const float dimmed = lit ? 1.0f : 0.75f;       // tracks that are not highlighted are dimmed
            const float all = muteFade * moved * dimmed;
            fill       = selected ? 0.42f : (lit ? 0.12f : 0.08f) * all;
            outline    = muted ? 0.7f * all : moved * (lit ? 0.85f : 0.7f);   // unmuted tracks get a firmer outline
            titleBar   = 0.65f * (lit ? 1.0f : 0.85f) * muteFade;
            titleText  = 0.95f * muteFade;
            notes      = muted ? all : moved * (lit ? 0.9f : 0.75f);          // notes are firmer too
            decoration = all;                                                  // loop dividers and icing
        }
    };
}

void TimelineComponent::applyColours()
{
    nameEditor.setColour(juce::TextEditor::backgroundColourId, bg);
    nameEditor.setColour(juce::TextEditor::textColourId, text);
    nameEditor.setColour(juce::TextEditor::outlineColourId, accent);
    nameEditor.setColour(juce::TextEditor::focusedOutlineColourId, accent);
}

TimelineComponent::TimelineComponent(const Song& s, Sequencer& q) : song(s), sequencer(q)
{
    addAndMakeVisible(overlay);   // the position line (drawn on top, lets all mouse clicks through)
    applyColours();
    nameEditor.setFont(juce::FontOptions(Palette::fs(14.0f)));
    nameEditor.setIndents(3, 0);
    nameEditor.setBorder({ 0, 0, 0, 0 });
    nameEditor.onReturnKey = [this] { commitRename(); };
    nameEditor.onEscapeKey = [this] { renamingTrack = -1; renamingClip = -1; nameEditor.setVisible(false); if (auto* p = getParentComponent()) p->grabKeyboardFocus(); };
    nameEditor.onFocusLost = [this] { commitRename(); };
    addChildComponent(nameEditor);
}

void TimelineComponent::scrollToPlayhead()
{
    const double beat = sequencer.getPositionBeats();
    const double visible = (getWidth() - headerW) / ppb;
    if (beat < viewStart || beat > viewStart + visible - 0.5)
        viewStart = juce::jmax(minViewStart, std::floor(beat / song.barBeats()) * song.barBeats() - song.barBeats());   // one bar of context before it
    repaint();
}

void TimelineComponent::followPlayhead()
{
    // Intentionally empty: the view never jumps by itself when the playhead leaves the screen.
    // Scroll with the mouse wheel instead.
}

void TimelineComponent::beginRename(int t)
{
    renamingTrack = t;
    nameEditor.setBounds(nameRect(t).expanded(0, 2));
    nameEditor.setText(juce::String(song.tracks[(size_t) t].name), false);
    nameEditor.setVisible(true);
    nameEditor.grabKeyboardFocus();
    nameEditor.selectAll();
}

void TimelineComponent::beginRenameClip(int t, int i)
{
    const auto& cl = song.tracks[(size_t) t].clips[(size_t) i];
    renamingTrack = -1;
    renamingClipTrack = t;
    renamingClip = i;
    const int lane = isCollapsed(t) ? 0 : cl.lane;
    const int x = juce::jmax((int) beatToX(cl.start) + 3, headerW + 3);
    nameEditor.setFont(juce::FontOptions(Palette::fs(11.0f)));
    nameEditor.setBounds(x, clipTop(t, lane) - 1, juce::jmax(90, juce::jmin(220, (int) (cl.length * ppb) - 6)), 16);
    nameEditor.setText(cl.name.empty() ? (laneCount(t) > 1 ? "Take " + juce::String(lane + 1) : "Clip " + juce::String(i + 1)) : juce::String(cl.name), false);
    nameEditor.setVisible(true);
    nameEditor.grabKeyboardFocus();
    nameEditor.selectAll();
}

void TimelineComponent::commitRename()
{
    if (renamingClip >= 0)
    {
        const int t = renamingClipTrack, i = renamingClip;
        renamingClip = -1;
        renamingClipTrack = -1;
        const auto name = nameEditor.getText().trim();
        nameEditor.setVisible(false);
        nameEditor.setFont(juce::FontOptions(Palette::fs(14.0f)));
        if (t >= 0 && t < numTracks() && i >= 0 && i < (int) song.tracks[(size_t) t].clips.size() && onRenameClip)
            onRenameClip(t, i, name);
        if (auto* p = getParentComponent())
            p->grabKeyboardFocus();
        return;
    }
    const int t = renamingTrack;
    if (t < 0)
        return;
    renamingTrack = -1;
    const auto name = nameEditor.getText().trim();
    nameEditor.setVisible(false);
    if (name.isNotEmpty() && t < numTracks() && onRenameTrack)
        onRenameTrack(t, name);
    if (auto* p = getParentComponent())
        p->grabKeyboardFocus();
}

void TimelineComponent::resized()
{
    clampScroll();
    overlay.setBounds(getLocalBounds());
    markDirty();
    shownX = -1000;   // forces the position line to be drawn again
}

double TimelineComponent::playheadBeat()
{
    if (countdown > 0)
        return liveStart;   // the count-in does not move the position line
    return steady.get(sequencer, song.bpm, latencySeconds ? latencySeconds() : 0.0);
}

// Position line: 2 px, no shadow.
void TimelineComponent::paintPlayhead(juce::Graphics& g)
{
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(headerW, 0, getWidth() - headerW, getHeight());
    // Behind the clips of every audible track: two slow, very transparent waves in the track's colour. Their height follows the level.
    {
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        const float x0 = (float) headerW, x1 = (float) getWidth();
        for (int t = 0; t < numTracks() && t < maxTracks; ++t)
        {
            if (isCollapsed(t))
                continue;
            const auto c = Palette::trackColour(song.tracks[(size_t) t].colour);
            for (int lane = 0; lane < laneCount(t) && lane < maxLanesShown; ++lane)
            {
                const float pl = pulse[t][lane];
                if (pl < 0.004f)
                    continue;
                const float top = (float) clipTop(t, lane), h = (float) laneHeight(t), mid = top + h * 0.5f;
                for (int layer = 0; layer < 2; ++layer)
                {
                    const float amp = h * (layer == 0 ? 0.22f : 0.13f) * pl;
                    const float length = layer == 0 ? 190.0f : 110.0f;
                    const double speed = layer == 0 ? 0.35 : -0.55;
                    juce::Path wave;
                    for (float x = x0; x <= x1 + 14.0f; x += 14.0f)
                    {
                        const float y = mid + amp * std::sin((x / length + (float) (now * speed)) * juce::MathConstants<float>::twoPi);
                        if (x == x0) wave.startNewSubPath(x, y); else wave.lineTo(x, y);
                    }
                    juce::Path filled(wave);
                    filled.lineTo(x1 + 14.0f, top + h);
                    filled.lineTo(x0, top + h);
                    filled.closeSubPath();
                    g.setColour(c.withAlpha(0.04f * pl));
                    g.fillPath(filled);
                }
            }
        }
    }
    if (shownX < headerW)
        return;
    g.setColour(shownRec ? rec : play);
    g.fillRect(juce::jmax(shownX - 1, headerW), 0, 2, shownBottom);   // at the very start the line sits fully inside the timeline, not half under the header
}

// Called on every screen refresh: moves the position line by repainting only the old and the new strip.
void TimelineComponent::tickPlayhead()
{
    // Holding the mouse button on a track header (without moving) switches the track's solo.
    if (headerDownT >= 0 && !headerDragging && !headerLongFired && !holdCancelled && juce::Time::getMillisecondCounter() - headerDownMs >= 500)
    {
        headerLongFired = true;
        if (headerDownT < numTracks() && downOnEmpty && laneCount(headerDownT) > 1 && headerDownLane >= 0 && onSetLaneSolo)
            onSetLaneSolo(headerDownT, headerDownLane, ((soloedLanes[headerDownT] >> headerDownLane) & 1u) == 0);   // a lane of a multi-lane track
        else if (headerDownT < numTracks() && onSetSolo)
            onSetSolo(headerDownT, !soloed[headerDownT]);
        repaint();
    }

    for (int t = 0; t < numTracks() && t < maxTracks; ++t)
    {
        // Every lane has its own wave, shown while the lane still has notes to play (also in clips further ahead).
        const double head = sequencer.getPositionBeats();
        const auto& clips = song.tracks[(size_t) t].clips;
        bool laneAudible[maxLanesShown] = {};
        if (sequencer.isPlaying() && !song.tracks[(size_t) t].mute && trackSounds(t) && !isCollapsed(t))
            for (int ci = 0; ci < (int) clips.size(); ++ci)
            {
                const auto& clip = clips[(size_t) ci];
                const int lane = juce::jlimit(0, maxLanesShown - 1, clip.lane);
                if (laneAudible[lane] || head >= clip.start + clip.length || !clipSounds(t, ci))
                    continue;
                forEachClipNote(clip, [&](double ns, double nlen, const Note&) { if (ns + nlen > head) laneAudible[lane] = true; });
            }
        bool any = false;
        for (int lane = 0; lane < maxLanesShown; ++lane)
        {
            const float target = laneAudible[lane] ? 0.45f + 0.55f * juce::jmin(1.0f, meterLevels[t] * 1.6f) : 0.0f;
            float& p = pulse[t][lane];
            p += (target - p) * (target > p ? 0.16f : 0.10f);   // quick but still smooth rise and fall
            if (p < 0.004f && target == 0.0f)
                p = 0.0f;
            any = any || p > 0.0f;
        }
        if (any)
            overlay.repaint(headerW, laneTop(t), getWidth() - headerW, blockH(t));
    }

    {
        juce::uint64 sig = sequencer.isPlaying() ? 2166136261ull : 1ull;
        for (const auto& p : allSelected())
            sig = (sig ^ (juce::uint64) (p.first * 1000 + p.second + 1)) * 1099511628211ull;
        if (sig != clipSoloSig)
        {
            clipSoloSig = sig;
            overlay.repaint();
        }
    }
    const int x = (int) beatToX(playheadBeat());
    const int bottom = laneTop(numTracks());
    const bool recording = sequencer.isRecording();
    if (x == shownX && bottom == shownBottom && recording == shownRec)
        return;
    overlay.repaint(shownX - 3, 0, 7, shownBottom);
    shownX = x;
    shownBottom = bottom;
    shownRec = recording;
    overlay.repaint(x - 3, 0, 7, bottom);
}

bool TimelineComponent::needsFullRepaint()
{
    if (!sequencer.isPlaying() || sequencer.isRecording() || showLive || countdown > 0)
        return true;   // stopped: as before; recording: the take grows
    for (int p = 0; p < 128; ++p)
        if (sequencer.isNoteHeld(p))
            return true;   // a held key grows a note

    // Playing: a lane only changes when one of its notes starts or ends sounding; then only that lane is redrawn.
    const double head = sequencer.getPositionBeats();
    for (int t = 0; t < numTracks() && t < maxTracks; ++t)
    {
        juce::uint64 sig = 1469598103934665603ull;
        if (!song.tracks[(size_t) t].mute && !isCollapsed(t))
        {
            const auto& clips = song.tracks[(size_t) t].clips;
            for (int ci = 0; ci < (int) clips.size(); ++ci)
            {
                const auto& clip = clips[(size_t) ci];
                if (head < clip.start || head >= clip.start + clip.length)
                    continue;
                if (!clipSounds(t, ci))
                    continue;
                int idx = 0;
                forEachClipNote(clip, [&](double ns, double nlen, const Note&)
                {
                    if (head >= ns && head < ns + nlen)
                        sig = (sig ^ (juce::uint64) (ci * 7919 + idx)) * 1099511628211ull;
                    ++idx;
                });
            }
        }
        if (sig != trackSoundSig[t])
        {
            trackSoundSig[t] = sig;
            repaint(headerW, laneTop(t), getWidth() - headerW, blockH(t));
        }
    }
    return false;
}

void TimelineComponent::paint(juce::Graphics& g)
{
    const float scale = juce::jmax(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int pw = juce::roundToInt((float) getWidth() * scale), ph = juce::roundToInt((float) getHeight() * scale);
    if (pw <= 0 || ph <= 0)
        return;
    if (!cache.isValid() || cache.getWidth() != pw || cache.getHeight() != ph || cacheScale != scale)
    {
        cache = juce::Image(juce::Image::ARGB, pw, ph, false);
        cacheScale = scale;
        markDirty();
    }
    if (!dirty.isEmpty())
    {
        juce::Graphics cg(cache);
        cg.addTransform(juce::AffineTransform::scale(scale));
        cg.reduceClipRegion(dirty);
        dirty.clear();
        paintContent(cg);
    }
    g.drawImage(cache, 0, 0, getWidth(), getHeight(), 0, 0, pw, ph);
    if (headerDragging && headerDownT >= 0 && headerDownT < numTracks() && headerDropIdx >= 0)
    {
        // The track being moved is dimmed; a line shows where it will land.
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRect(0, laneTop(headerDownT), getWidth(), blockH(headerDownT));
        const int lineY = headerDropIdx > headerDownT ? laneTop(headerDropIdx) + blockH(headerDropIdx) : laneTop(headerDropIdx);
        g.setColour(Palette::armedMark);
        g.fillRect(0, lineY - 2, getWidth(), 4);
    }
}

void TimelineComponent::paintContent(juce::Graphics& g)
{
    clampScroll();
    const int w = getWidth();
    const int n = numTracks();
    const int bottom = laneTop(n);
    g.fillAll(bg);

    for (int t = 0; t < n; ++t)
    {
        const auto laneShaded = Palette::flatLanes ? laneBg : laneBg.darker(0.35f);   // (the dark theme sinks the lanes below the background)
        g.setColour(lit(t) ? laneShaded.interpolatedWith(laneArm, 0.55f) : laneShaded);   // the active lane is only slightly lighter
        g.fillRect(headerW, laneTop(t), w - headerW, blockH(t));
    }
    if (Palette::crumb.getAlpha() > 0)   // sponge crumbs: a tiled sprinkle of tiny dots over the lanes
    {
        static juce::Image tile;
        static juce::uint32 tileColour = 0;
        if (!tile.isValid() || tileColour != Palette::crumb.getARGB())
        {
            tile = juce::Image(juce::Image::ARGB, 10, 10, true);
            juce::Graphics tg(tile);
            tg.setColour(Palette::crumb);
            tg.fillEllipse(4.0f, 4.0f, 1.8f, 1.8f);
            tileColour = Palette::crumb.getARGB();
        }
        g.setTiledImageFill(tile, headerW, 0, 1.0f);
        for (int t = 0; t < n; ++t)
            g.fillRect(headerW, laneTop(t), w - headerW, blockH(t));
    }

    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(headerW, 0, w - headerW, getHeight());

        const auto first = (juce::int64) std::floor(viewStart);
        const auto last = (juce::int64) std::ceil(xToBeat((float) w));
        const double barLen = song.barBeats();
        const int labelStep = juce::jmax(1, (int) std::ceil(36.0 / (barLen * ppb)));   // keep bar numbers from overlapping
        g.setFont(Palette::fs(12.0f));
        // Finer grid (the snap setting) between the beats when there is room for it.
        if (clipSnap < 1.0 && clipSnap * ppb >= 7.0)
        {
            g.setColour(gridSub.withAlpha(0.45f));
            for (double b = (double) first; b <= (double) last; b += clipSnap)
                if (std::abs(b - std::round(b)) > 1.0e-6)
                    g.drawVerticalLine((int) beatToX(b), (float) rulerH, (float) getHeight());
        }

        for (auto b = first; b <= last; ++b)
        {
            const float x = beatToX((double) b);
            if (std::abs(std::fmod((double) b, barLen)) < 1.0e-6 || ppb < 10.0)
                continue;   // bars are drawn below; zoomed far out: bar lines only
            g.setColour(gridBeat.withAlpha(0.4f));   // the grid stays in the background
            g.drawVerticalLine((int) x, (float) rulerH, (float) getHeight());
        }
        for (auto k = (juce::int64) std::floor((double) first / barLen); (double) k * barLen <= (double) last; ++k)
        {
            if (k < 0)
                continue;
            const float x = beatToX((double) k * barLen);
            g.setColour(gridBar.withAlpha(0.6f));
            g.drawVerticalLine((int) x, 0.0f, (float) getHeight());
            if (ppb >= 34.0)   // room enough: bar.beat numbers (1.1, 1.2, 1.3, 1.4, 2.1 ...)
            {
                for (int j = 0; (double) j < barLen - 1.0e-9; ++j)
                {
                    const float bx = beatToX((double) k * barLen + j);
                    g.setColour(dim.withAlpha(j == 0 ? 1.0f : 0.65f));
                    g.drawText(juce::String(k + 1) + "." + juce::String(j + 1), (int) bx + 4, 4, 40, 18, juce::Justification::left);
                }
            }
            else if (k % labelStep == 0)
            {
                g.setColour(dim);
                g.drawText(juce::String(k + 1), (int) x + 4, 4, 40, 18, juce::Justification::left);
            }
        }

        // Below the last track the grid is only a faint hint.
        g.setColour((Palette::lightTheme ? laneBg : bg).withAlpha(0.9f));   // light theme: the same cream as an unmuted lane
        g.fillRect(headerW, bottom, w - headerW, getHeight() - bottom);

        // Section markers: a faint line down the lanes and a flag with the name in the ruler.
        for (int i = 0; i < (int) song.markers.size(); ++i)
        {
            const double beat = i == markerDrag ? markerDragBeat : song.markers[(size_t) i].beat;
            const auto r = markerRect(i, beat);
            g.setColour(accent.withAlpha(0.35f));
            g.drawVerticalLine(r.getX(), (float) rulerH, (float) juce::jmin(bottom, getHeight()));
        }

        const double head = countdown > 0 ? liveStart : sequencer.getPositionBeats();   // the count-in does not move the playhead
        const bool playing = sequencer.isPlaying();

        // One pitch scale for everything in the lanes (clips, the take being recorded, held keys),
        // so a held key and its growing note always sit on the same line.
        // The pitch range moves in whole octaves (at least 3) and eases to its new position, so a note a bit
        // higher or lower than the rest never makes the notes jump.
        int lo = 127, hi = 0;
        auto include = [&](int p) { lo = juce::jmin(lo, p); hi = juce::jmax(hi, p); };
        for (auto& t : song.tracks)
            for (auto& c : t.clips)
                for (auto& note : c.notes) include(note.pitch);
        for (auto& note : liveNotes) include(note.pitch);
        for (int p = 0; p < 128; ++p)
            if (sequencer.isNoteHeld(p)) include(p);
        if (hi < lo) { lo = 48; hi = 83; }
        lo = lo / 12 * 12;
        hi = hi / 12 * 12 + 11;
        for (bool down = true; hi - lo + 1 < 36;)
        {
            if (down && lo >= 12) lo -= 12;
            else if (hi <= 115) hi += 12;
            else lo -= 12;
            down = !down;
        }
        {
            const double nowMs = juce::Time::getMillisecondCounterHiRes();
            const double dt = shownInit ? juce::jmin(100.0, nowMs - lastRangeMs) : 1000.0;
            lastRangeMs = nowMs;
            const float k = 1.0f - std::exp(-(float) dt / 70.0f);   // ~150 ms glide
            shownInit = true;
            shownBase += ((float) lo - shownBase) * k;
            shownSpan += ((float) (hi - lo + 1) - shownSpan) * k;
            if (std::abs(shownBase - (float) lo) > 0.02f || std::abs(shownSpan - (float) (hi - lo + 1)) > 0.02f)
                repaint();
            else { shownBase = (float) lo; shownSpan = (float) (hi - lo + 1); }
        }
        const float base = shownBase, span = shownSpan;
        auto noteY = [&](int pitch, int t, int lane = 0)
        {
            const float top = (float) clipTop(t, lane) + 17.0f, height = (float) laneHeight(t) - 36.0f;
            return top + height * (1.0f - ((float) pitch - base) / span);
        };

        // Clips
        for (int t = 0; t < n; ++t)
        {
            const auto& clips = song.tracks[(size_t) t].clips;
            for (int i = 0; i < (int) clips.size(); ++i)
            {
                const auto& clip = clips[(size_t) i];
                const int lane = isCollapsed(t) ? 0 : clip.lane;
                if (isCollapsed(t) && clip.lane > 0)
                    continue;   // a folded track shows only its main lane
                const float x0 = beatToX(clip.start), x1 = beatToX(clip.start + clip.length);
                const juce::Rectangle<float> r(x0, (float) clipTop(t, lane), x1 - x0, (float) clipRowH(t, lane) - 3.0f);
                if (!g.getClipBounds().toFloat().intersects(r.expanded(4.0f)))
                    continue;   // outside the part being redrawn
                const bool selected = isSelected(t, i);
                const bool beingMoved = dragMoving && t == dragTrack && i == dragClip;
                const ClipStyle style(selected, song.tracks[(size_t) t].mute || clip.muted, lit(t), beingMoved);

                const auto tc = Palette::trackColour(song.tracks[(size_t) t].colour);
                g.setColour(tc.withAlpha(style.fill));
                g.fillRoundedRectangle(r, 4.0f);
                if (selected)
                {
                    g.setColour(text);   // clean outline, drawn inside the clip so nothing is cut off at the edges
                    g.drawRoundedRectangle(r.reduced(1.25f), 4.0f, 2.0f);
                }
                else
                {
                    g.setColour(tc.withAlpha(style.outline));
                    g.drawRoundedRectangle(r, 4.0f, 1.0f);
                }

                if (!isCollapsed(t))
                {
                    // Title bar on every clip: "Take n" on tracks with take lanes, otherwise "Clip n".
                    const auto bar = r.withHeight(13.0f);
                    juce::Path title;
                    title.addRoundedRectangle(bar.getX(), bar.getY(), bar.getWidth(), bar.getHeight(), 4.0f, 4.0f, true, true, false, false);
                    g.setColour(tc.withAlpha(style.titleBar));
                    g.fillPath(title);
                    g.setColour(text.withAlpha(style.titleText));
                    g.setFont(juce::Font(juce::FontOptions(Palette::fs(10.5f), juce::Font::bold)));
                    const float tx = juce::jmax(bar.getX() + 5.0f, (float) headerW + 5.0f);
                    if (tx < bar.getRight() - 20.0f)
                        g.drawText((!clip.name.empty() ? juce::String(clip.name) : laneCount(t) > 1 ? "Take " + juce::String(lane + 1) : "Clip " + juce::String(i + 1)),
                                   (int) tx, (int) bar.getY(), juce::jmax(60, (int) (bar.getRight() - tx - 6.0f)), 13, juce::Justification::centredLeft);
                }

                if (clip.patternLength > 0.0)
                {
                    // Looped clip: faint dividers where the pattern repeats, and a loop mark.
                    g.setColour(tc.withAlpha(0.35f * style.decoration));
                    for (double b = clip.patternLength; b < clip.length - 1.0e-9; b += clip.patternLength)
                        g.drawVerticalLine((int) beatToX(clip.start + b), r.getY() + 2.0f, r.getBottom() - 2.0f);

                    // Frosting: a drip edge along the top of the clip says "this one loops".
                    juce::Path icing;
                    const float left = juce::jmax(r.getX() + 4.0f, (float) headerW), right = r.getRight() - 4.0f;
                    const float step = 12.0f;
                    icing.startNewSubPath(left, r.getY() + 1.0f);
                    float x = left;
                    for (int k = 0; x < right && k < 400; ++k)
                    {
                        const float xe = juce::jmin(x + step, right);
                        const float drip = (k % 3 == 1) ? 7.0f : 4.0f;
                        icing.quadraticTo((x + xe) * 0.5f, r.getY() + 1.0f + drip * 2.0f, xe, r.getY() + 1.0f);
                        x = xe;
                    }
                    icing.closeSubPath();
                    g.setColour(tc.brighter(0.2f).withAlpha(0.75f * style.decoration));
                    g.fillPath(icing);
                }

                // Does this clip actually sound? Highlighted clips play alone; otherwise a highlighted track does (except while recording).
                const bool clipPlays = clipSounds(t, i);
                if (!isCollapsed(t))
                forEachClipNote(clip, [&](double ns, double nlen, const Note& note)
                {
                    const bool sounding = playing && clipPlays && !song.tracks[(size_t) t].mute && head >= ns && head < ns + nlen;
                    const float ny = noteY(note.pitch, t, lane);
                    const float thick = ((sounding ? 4.0f : 3.0f) + 3.0f * note.velocity);   // louder = chunkier sprinkle
                    const float w = juce::jmax(3.0f, (float) (nlen * ppb));
                    {
                        // Release tail: the sound keeps fading after the note ends (the track's envelope), drawn as a faint fading bar.
                        const double tailBeats = noteTailEnd(song, t, i, ns + nlen) - (ns + nlen);
                        const float tw = (float) (tailBeats * ppb);
                        if (tw > 5.0f && tailBeats * 60.0 / song.bpm >= 0.8)   // only long tails (0.8 s or more) are worth showing
                        {
                            const auto col = Palette::pitchColour(note.pitch).withAlpha(style.notes);
                            const float x = beatToX(ns) + w - 2.0f, th = thick * 0.55f;
                            g.setGradientFill(juce::ColourGradient(col.withMultipliedAlpha(0.5f), x, 0.0f, col.withAlpha(0.0f), x + tw, 0.0f, false));
                            g.fillRoundedRectangle(x, ny - th * 0.5f + 2.0f, tw, th, th * 0.5f);
                        }
                    }
                    const float nx = beatToX(ns), nyTop = ny - thick * 0.5f + 2.0f, rad = juce::jmin(thick, w) * 0.5f;
                    if (sounding)   // a note that plays right now: just a little lighter, no glow
                        g.setColour(Palette::pitchColour(note.pitch).interpolatedWith(Palette::soundingNote, 0.3f));
                    else
                        g.setColour(Palette::pitchColour(note.pitch).withAlpha(style.notes));
                    g.fillRoundedRectangle(nx, nyTop, w, thick, rad);
                });
            }
        }

        // Volume automation lines (a line from the first to the last point, flat outside them).
        for (int t = 0; t < n; ++t)
        {
            const auto& pts = song.tracks[(size_t) t].volumeAuto;
            if (autoMode[t] == 0 || isCollapsed(t))
                continue;   // the volume button decides: hidden / shown / editable
            const auto col = Palette::trackColour(song.tracks[(size_t) t].colour).brighter(0.3f);
            const float xl = (float) headerW, xr = (float) w;
            juce::Path line;
            if (pts.empty())
            {
                line.startNewSubPath(xl, autoY(t, 1.0f));
                line.lineTo(xr, autoY(t, 1.0f));
            }
            else
            {
                line.startNewSubPath(xl, autoY(t, pts.front().value));
                for (auto& p : pts)
                    line.lineTo(beatToX(p.beat), autoY(t, p.value));
                line.lineTo(xr, autoY(t, pts.back().value));
            }
            g.setColour(col.withAlpha(autoEdit(t) ? 0.95f : 0.6f));
            g.strokePath(line, juce::PathStrokeType(autoEdit(t) ? 2.0f : 1.6f));
            if (autoEdit(t))
                for (auto& p : pts)
                {
                    g.setColour(col);
                    g.fillEllipse(beatToX(p.beat) - 4.5f, autoY(t, p.value) - 4.5f, 9.0f, 9.0f);
                    g.setColour(bg);
                    g.drawEllipse(beatToX(p.beat) - 4.5f, autoY(t, p.value) - 4.5f, 9.0f, 9.0f, 1.0f);
                }
        }

        // Muted tracks: a dark grey veil over the whole lane, clips and empty space alike.
        for (int t = 0; t < n; ++t)
            if (song.tracks[(size_t) t].mute)
            {
                g.setColour(Palette::muteWash.withAlpha(0.6f));   // neutral wash: dims and removes the colour
                g.fillRect(headerW, laneTop(t), w - headerW, blockH(t));
            }

        // Clip edge being trimmed: outline of the new extent.
        if (trimMode != 0 && dragTrack < n)
        {
            const int dl = dragClip >= 0 && dragClip < (int) song.tracks[(size_t) dragTrack].clips.size() ? song.tracks[(size_t) dragTrack].clips[(size_t) dragClip].lane : 0;
            const juce::Rectangle<float> r(beatToX(trimStart), (float) clipTop(dragTrack, dl),
                                           (float) ((trimEnd - trimStart) * ppb), (float) clipRowH(dragTrack, dl) - 3.0f);
            g.setColour(text.withAlpha(0.15f));
            g.fillRoundedRectangle(r, 4.0f);
            g.setColour(text);
            g.drawRoundedRectangle(r, 4.0f, 1.5f);
        }

        // Several clips dragged together: outline of where they will land.
        if (groupMoving)
            for (const auto& sel : allSelected())
                if (sel.first < n && sel.second < (int) song.tracks[(size_t) sel.first].clips.size())
                {
                    const auto& gc = song.tracks[(size_t) sel.first].clips[(size_t) sel.second];
                    const juce::Rectangle<float> gr(beatToX(gc.start + groupDelta), (float) clipTop(sel.first, gc.lane),
                                                    (float) (gc.length * ppb), (float) clipRowH(sel.first, gc.lane) - 3.0f);
                    g.setColour(text.withAlpha(0.15f));
                    g.fillRoundedRectangle(gr, 4.0f);
                    g.setColour(text);
                    g.drawRoundedRectangle(gr, 4.0f, 1.5f);
                }

        // Clip being dragged: outline where it will land.
        if (dragMoving && dragTrack < n && dragClip < (int) song.tracks[(size_t) dragTrack].clips.size())
        {
            const auto& clip = song.tracks[(size_t) dragTrack].clips[(size_t) dragClip];
            const int gl = juce::jlimit(0, laneCount(ghostTrack) - 1, ghostLane);
            const juce::Rectangle<float> r(beatToX(ghostStart), (float) clipTop(ghostTrack, gl),
                                           (float) (clip.length * ppb), (float) clipRowH(ghostTrack, gl) - 3.0f);
            g.setColour(text.withAlpha(0.15f));
            g.fillRoundedRectangle(r, 4.0f);
            g.setColour(text);
            g.drawRoundedRectangle(r, 4.0f, 1.5f);
        }

        // Take being recorded: grows with the playhead, notes appear as you play them.
        if (showLive && head >= liveStart && armedTrack >= 0 && armedTrack < n)
        {
            const int ll = liveLane();
            const juce::Rectangle<float> r(beatToX(liveStart), (float) clipTop(armedTrack, ll),
                                           beatToX(head) - beatToX(liveStart), (float) clipRowH(armedTrack, ll) - 3.0f);
            g.setColour(rec.withAlpha(0.12f));
            g.fillRoundedRectangle(r, 4.0f);
            g.setColour(rec.withAlpha(0.7f));
            g.drawRoundedRectangle(r, 4.0f, 1.0f);
            if (ll > 0)
            {
                const auto bar = r.withHeight(13.0f);
                juce::Path title;
                title.addRoundedRectangle(bar.getX(), bar.getY(), bar.getWidth(), bar.getHeight(), 4.0f, 4.0f, true, true, false, false);
                g.setColour(rec.withAlpha(0.7f));
                g.fillPath(title);
                g.setColour(text);
                g.setFont(juce::Font(juce::FontOptions(Palette::fs(10.5f), juce::Font::bold)));
                const float tx = juce::jmax(bar.getX() + 5.0f, (float) headerW + 5.0f);
                if (tx < bar.getRight() - 20.0f)
                    g.drawText("Take " + juce::String(ll + 1), (int) tx, (int) bar.getY(), 60, 13, juce::Justification::centredLeft);
            }

            g.setColour(rec);
            for (auto& note : liveNotes)
                g.fillRect(beatToX(note.start), noteY(note.pitch, armedTrack, ll),
                           juce::jmax(2.0f, (float) (note.length * ppb)), ll > 0 ? 3.0f : 4.0f);
        }

        // Playhead
        const float px = beatToX(head);

        // Keys currently held on the controller, shown at the playhead in the armed track.
        if (armedTrack >= 0 && armedTrack < n)
        {
            const double nowMs = juce::Time::getMillisecondCounterHiRes();
            for (int p = 0; p < 128; ++p)
                if (sequencer.isNoteHeld(p))
                {
                    if (sequencer.isRecording() || heldSince[p] == 0.0)
                    {
                        g.setColour(Palette::soundingNote);
                        g.fillRoundedRectangle(px - 7.0f, noteY(p, armedTrack, liveLane()) - 1.0f, 14.0f, 6.0f, 2.0f);
                    }
                    else
                    {
                        // Not recording: the note grows to the right for as long as the key is held, then disappears.
                        const double beats = (nowMs - heldSince[p]) / 1000.0 * song.bpm / 60.0;
                        const float x0 = beatToX(heldStartBeat[p]);
                        const float w = juce::jmax(6.0f, (float) (beats * ppb));
                        g.setColour(Palette::pitchColour(p));
                        g.fillRoundedRectangle(x0, noteY(p, armedTrack, liveLane()) - 1.0f, w, 6.0f, 3.0f);
                    }
                }
        }

    }

    // Empty area below the lanes: a hint instead of a blank void.
    if (bottom < getHeight() - 30)
    {
        g.setColour(dim.withAlpha(0.6f));
        g.setFont(Palette::fs(13.0f));
        g.drawText(armedTrack < 0 ? "No track is highlighted: all tracks play. Click a track to highlight it, play it alone and record on it."
                                       : "T adds a track   -   I changes the instrument   -   R records on the armed track",
                   headerW, bottom + 10, w - headerW, 20, juce::Justification::centred);
    }

    // Soloed take lanes carry a small S at their left edge.
    for (int t = 0; t < n && t < maxTracks; ++t)
        for (int l = 0; l < laneCount(t) && l < 32; ++l)
            if (((soloedLanes[t] >> l) & 1u) != 0 && !isCollapsed(t))
            {
                const juce::Rectangle<float> sb((float) headerW + 4.0f, (float) clipTop(t, l) + 18.0f, 16.0f, 14.0f);
                g.setColour(accent);
                g.fillRoundedRectangle(sb, 3.0f);
                g.setColour(bg);
                g.setFont(Palette::fs(11.0f));
                g.drawText("S", sb.toNearestInt(), juce::Justification::centred);
            }

    // Track headers
    g.setColour(bg);
    g.fillRect(0, 0, headerW, getHeight());
    // Little equalizer next to a track's name while that track is actually being played.
    auto trackPlays = [&](int t)
    {
        if (!sequencer.isPlaying() || song.tracks[(size_t) t].mute)
            return false;
        return trackSounds(t);
    };
    auto drawSolo = [&](int t)
    {
        const auto sr = soloRect(t);
        g.setColour(soloed[t] ? accent : track);
        g.fillRoundedRectangle(sr.toFloat(), 3.0f);
        g.setColour(soloed[t] ? bg : dim);
        g.setFont(Palette::fs(12.0f));
        g.drawText("S", sr, juce::Justification::centred);
    };
    auto drawPlayingBars = [&](int t, float x, float yBottom, juce::Colour c)
    {
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        for (int k = 0; k < 4; ++k)
        {
            const float h = 3.0f + 7.0f * (0.5f + 0.5f * (float) std::sin(now * (7.0 + 2.3 * k) + k * 1.7 + t));
            g.setColour(c);
            g.fillRoundedRectangle(x + k * 3.5f, yBottom - h, 2.4f, h, 1.0f);
        }
    };

    for (int t = 0; t < n; ++t)
    {
        const auto& tr = song.tracks[(size_t) t];
        const int top = laneTop(t);
        if (lit(t))
        {
            g.setColour(Palette::headerArmed);   // active header: a little lighter, still purple
            g.fillRect(0, top, headerW - 1, blockH(t));
            g.setColour(sequencer.isRecording() && t == armedTrack ? rec : Palette::armedMark);
            g.fillRect(0, top, 5, blockH(t));   // arm marker
        }

        // Take lanes under the track: a thin line above each.
        for (int l = 1; l < laneCount(t); ++l)
        {
            g.setColour(gridBar.withAlpha(0.35f));
            g.drawHorizontalLine(clipTop(t, l) - 2, 0.0f, (float) w);
        }

        {
            // Fold / unfold arrow
            const auto cr = collapseRect(t).toFloat();
            juce::Path tri;
            if (tr.collapsed)
                tri.addTriangle(cr.getX() + 5.0f, cr.getY() + 3.0f, cr.getX() + 5.0f, cr.getBottom() - 3.0f, cr.getRight() - 3.0f, cr.getCentreY());
            else
                tri.addTriangle(cr.getX() + 3.0f, cr.getY() + 5.0f, cr.getRight() - 3.0f, cr.getY() + 5.0f, cr.getCentreX(), cr.getBottom() - 3.0f);
            g.setColour(dim);
            g.fillPath(tri);
        }

        if (tr.collapsed)   // a folded track shows just its name and the mute button
        {
            if (renamingTrack != t)
            {
                g.setColour(tr.mute ? dim : text);
                g.setFont(Palette::fs(13.0f));
                g.drawText(juce::String(tr.name), nameRect(t), juce::Justification::left);
                if (trackPlays(t))
                {
                    const auto nr = nameRect(t);
                    const float tw = juce::Font(juce::FontOptions(Palette::fs(13.0f))).getStringWidthFloat(juce::String(tr.name));
                    drawPlayingBars(t, juce::jmin((float) nr.getRight() - 14.0f, (float) nr.getX() + tw + 8.0f), (float) nr.getBottom() - 4.0f,
                                    Palette::trackColour(tr.colour));
                }
            }
            drawSolo(t);
            const auto mc = muteRect(t);
            g.setColour(tr.mute ? muted : track);
            g.fillRoundedRectangle(mc.toFloat(), 3.0f);
            g.setColour(tr.mute ? bg : dim);
            g.setFont(Palette::fs(12.0f));
            g.drawText("M", mc, juce::Justification::centred);
            continue;
        }

        {
            const auto pr = arpRect(t).toFloat();
            const bool aon = tr.arp.on;
            g.setColour(aon ? accent : Palette::control);
            g.fillRoundedRectangle(pr, 3.0f);
            g.setColour(aon ? bg : dim);
            g.setFont(Palette::fs(9.5f));
            g.drawText("ARP", pr, juce::Justification::centred);
            const auto mr = arpMoreRect(t).toFloat();   // little arrow = settings
            g.setColour(Palette::control);
            g.fillRoundedRectangle(mr, 3.0f);
            juce::Path arrow;
            arrow.addTriangle(mr.getCentreX() - 3.0f, mr.getCentreY() - 1.5f, mr.getCentreX() + 3.0f, mr.getCentreY() - 1.5f, mr.getCentreX(), mr.getCentreY() + 2.0f);
            g.setColour(aon ? accent : dim);
            g.fillPath(arrow);
        }
        {
            const auto ar = autoRect(t).toFloat();
            const bool on = autoEdit(t), shown = autoMode[t] == 1, has = !tr.volumeAuto.empty();
            g.setColour(on ? accent : Palette::control);
            g.fillRoundedRectangle(ar, 3.0f);
            if (shown)
            {
                g.setColour(accent);
                g.drawRoundedRectangle(ar.reduced(0.75f), 3.0f, 1.5f);   // shown, not editable: outline only
            }
            juce::Path ramp;   // little "volume line" icon
            ramp.startNewSubPath(ar.getX() + 3.0f, ar.getBottom() - 4.0f);
            ramp.lineTo(ar.getX() + 8.0f, ar.getBottom() - 8.0f);
            ramp.lineTo(ar.getX() + 11.0f, ar.getBottom() - 6.0f);
            ramp.lineTo(ar.getRight() - 3.0f, ar.getY() + 4.0f);
            g.setColour(on ? bg : (has || shown) ? accent : dim);
            g.strokePath(ramp, juce::PathStrokeType(1.6f));
            if (has && autoMode[t] == 0)
            {
                // A volume line exists but is hidden: it still shapes the sound, so the button carries a warning dot.
                g.setColour(Palette::amber);
                g.fillEllipse(ar.getRight() - 6.5f, ar.getY() + 1.5f, 5.0f, 5.0f);
            }
        }

        if (renamingTrack != t)
        {
            g.setColour(tr.mute ? dim : text);
            g.setFont(Palette::fs(14.0f));
            g.drawText(juce::String(tr.name), nameRect(t), juce::Justification::left);
        }
        if (trackPlays(t))
        {
            const auto nr = nameRect(t);
            const float tw = juce::Font(juce::FontOptions(Palette::fs(14.0f))).getStringWidthFloat(juce::String(tr.name));
            drawPlayingBars(t, juce::jmin((float) nr.getRight() - 14.0f, (float) nr.getX() + tw + 8.0f), (float) nr.getBottom() - 4.0f,
                            Palette::trackColour(tr.colour));
        }

        if (laneHeight(t) >= 56)
        {
            g.setColour(Palette::trackColour(song.tracks[(size_t) t].colour).withAlpha(0.9f));
            g.setFont(Palette::fs(11.5f));
            g.drawText(tr.instrument == Instrument::vst ? juce::String(tr.vstName) : juce::String(instrumentLabel(tr.instrument)),
                       instrumentRect(t), juce::Justification::left);
        }

        if (laneHeight(t) >= 56)
        {
            const auto er = envRect(t).toFloat();
            const bool eon = tr.env.custom;
            g.setColour(eon ? accent : track);
            g.fillRoundedRectangle(er, 3.0f);
            g.setColour(eon ? bg : dim);
            g.setFont(Palette::fs(10.5f));
            g.drawText("ENV", er, juce::Justification::centred);

            const auto fr = fxRect(t);
            const bool hasFx = !tr.effects.empty();
            g.setColour(hasFx ? accent : track);   // lit like ENV / ARP when the track has effects
            g.fillRoundedRectangle(fr.toFloat(), 3.0f);
            g.setColour(hasFx ? bg : dim);
            g.setFont(Palette::fs(10.5f));
            g.drawText(tr.effects.empty() ? juce::String("FX") : "FX " + juce::String((int) tr.effects.size()) + "x", fr, juce::Justification::centred);
        }

        drawSolo(t);
        const auto m = muteRect(t);
        g.setColour(tr.mute ? muted : track);
        g.fillRoundedRectangle(m.toFloat(), 3.0f);
        g.setColour(tr.mute ? bg : dim);
        g.setFont(Palette::fs(12.0f));
        g.drawText("M", m, juce::Justification::centred);

        if (showFilters(t))
        {
            const bool synth = tr.instrument == Instrument::synth;
            const auto br = toneRect(t).toFloat();
            g.setColour(track);
            g.fillRoundedRectangle(br, 3.0f);
            g.setColour(dim);
            g.setFont(Palette::fs(10.5f));
            g.drawText(synth ? "Cutoff / Res" : "Tone / Decay", br, juce::Justification::centred);
        }

        // level meter: thin bar along the bottom of the header
        {
            const float lv = juce::jlimit(0.0f, 1.0f, t < maxTracks ? meterLevels[t] : 0.0f);
            const juce::Rectangle<float> mr(8.0f, (float) (top + laneHeight(t) - 6), (float) headerW - 18.0f, 3.0f);
            g.setColour(track);
            g.fillRoundedRectangle(mr, 1.5f);
            g.setColour(lv > 0.95f ? rec : lv > 0.7f ? muted : Palette::trackColour(song.tracks[(size_t) t].colour));
            g.fillRoundedRectangle(mr.withWidth(mr.getWidth() * lv), 1.5f);
        }

    }
    // Clear separation between tracks: a dark band (with a thin edge) under every lane and header.
    for (int t = 0; t < n; ++t)
    {
        const int y = laneTop(t) + blockH(t) - 3;
        if (!lit(t))
        {
            g.setColour(bg.darker(0.5f));
            g.fillRect(0, y, headerW, 3);   // the active track is highlighted all the way down
        }
        g.setColour(gridBar.withAlpha(0.5f));
        g.drawHorizontalLine(laneTop(t) + blockH(t) - 1, 0.0f, (float) w);

    }
    // The active track gets an outline around its header and lane.
    for (int t = 0; t < n; ++t)
        if (lit(t))
        {
            g.setColour((sequencer.isRecording() && t == armedTrack ? rec : Palette::armedMark).withAlpha(0.7f));
            g.drawRect(0, laneTop(t), w, blockH(t), 2);
        }
    g.setColour(gridBar);
    g.drawVerticalLine(headerW - 1, 0.0f, (float) getHeight());

    if (countdown > 0)
    {
        const auto area = juce::Rectangle<int>(headerW, rulerH, getWidth() - headerW, getHeight() - rulerH);
        const auto box = area.withSizeKeepingCentre(150, 150).toFloat();
        // Kitchen-timer dial: three arcs, one per count; the ones already counted are filled.
        g.setColour(bg.withAlpha(0.88f));
        g.fillEllipse(box);
        g.setColour(gridBar);
        g.drawEllipse(box.reduced(2.0f), 3.0f);
        const auto ring = box.reduced(12.0f);
        for (int k = 0; k < 3; ++k)
        {
            juce::Path arc;
            const float a0 = juce::MathConstants<float>::twoPi * (float) k / 3.0f + 0.12f;
            const float a1 = juce::MathConstants<float>::twoPi * (float) (k + 1) / 3.0f - 0.12f;
            arc.addCentredArc(ring.getCentreX(), ring.getCentreY(), ring.getWidth() * 0.5f, ring.getHeight() * 0.5f, 0.0f, a0, a1, true);
            g.setColour(k >= 3 - countdown ? juce::Colour(0xffffb877) : gridBeat);   // 3 -> all arcs lit... counted ones stay dim
            g.strokePath(arc, juce::PathStrokeType(6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour(rec);
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(72.0f), juce::Font::bold)));
        g.drawText(juce::String(countdown), box.toNearestInt().translated(0, -6), juce::Justification::centred);
        g.setColour(dim);
        g.setFont(Palette::fs(12.5f));
        g.drawText("get ready to bake", box.toNearestInt().translated(0, 44), juce::Justification::centred);
    }

    if (numTracks() < maxTracks)
    {
        g.setColour(dim);
        g.setFont(Palette::fs(12.5f));
        g.drawText("+ Add track", 10, 0, headerW - 62, rulerH, juce::Justification::centredLeft);
    }

    // Master volume: small bar in the corner next to "+ Add track".
    {
        const auto m = masterRect().toFloat();
        g.setColour(track);
        g.fillRoundedRectangle(m, 3.0f);
        g.setColour(accent);
        g.fillRoundedRectangle(m.withWidth(m.getWidth() * song.masterVolume), 3.0f);
        g.setColour(text);
        g.setFont(Palette::fs(9.5f));
        g.drawText("Master", m.toNearestInt(), juce::Justification::centred);
    }

    paintRulerBand(g);
    paintScrollBar(g);
}

// The ruler is painted last and opaque, so tracks scrolled up underneath it never show through.
void TimelineComponent::paintRulerBand(juce::Graphics& g)
{
    const int w = getWidth();
    g.setColour(bg);
    g.fillRect(0, 0, w, rulerH);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(headerW, 0, w - headerW, rulerH);
        const auto first = (juce::int64) std::floor(viewStart);
        const auto last = (juce::int64) std::ceil(xToBeat((float) w));
        const double barLen = song.barBeats();
        const int labelStep = juce::jmax(1, (int) std::ceil(36.0 / (barLen * ppb)));
        g.setFont(Palette::fs(12.0f));
        for (auto k = (juce::int64) std::floor((double) first / barLen); (double) k * barLen <= (double) last; ++k)
        {
            if (k < 0)
                continue;
            const float x = beatToX((double) k * barLen);
            g.setColour(gridBar.withAlpha(0.6f));
            g.drawVerticalLine((int) x, 0.0f, (float) rulerH);
            if (ppb >= 34.0)   // room enough: bar.beat numbers (1.1, 1.2, 1.3, 1.4, 2.1 ...)
            {
                for (int j = 0; (double) j < barLen - 1.0e-9; ++j)
                {
                    const float bx = beatToX((double) k * barLen + j);
                    g.setColour(dim.withAlpha(j == 0 ? 1.0f : 0.65f));
                    g.drawText(juce::String(k + 1) + "." + juce::String(j + 1), (int) bx + 4, 4, 40, 18, juce::Justification::left);
                }
            }
            else if (k % labelStep == 0)
            {
                g.setColour(dim);
                g.drawText(juce::String(k + 1), (int) x + 4, 4, 40, 18, juce::Justification::left);
            }
        }
        for (int i = 0; i < (int) song.markers.size(); ++i)   // section marker flags
        {
            const double beat = i == markerDrag ? markerDragBeat : song.markers[(size_t) i].beat;
            const auto r = markerRect(i, beat);
            g.setColour(accent.withAlpha(i == markerDrag ? 0.8f : 1.0f));
            g.fillRoundedRectangle(r.toFloat(), 3.0f);
            g.setColour(bg);
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(12.0f))).boldened());
            g.drawText(juce::String::fromUTF8(song.markers[(size_t) i].name.c_str()), r.reduced(5, 0), juce::Justification::centredLeft, true);
        }
    }
    g.setColour(gridBar);
    g.drawVerticalLine(headerW - 1, 0.0f, (float) rulerH);
    if (numTracks() < maxTracks)
    {
        g.setColour(dim);
        g.setFont(Palette::fs(12.5f));
        g.drawText("+ Add track", 10, 0, headerW - 62, rulerH, juce::Justification::centredLeft);
    }
    const auto m = masterRect().toFloat();
    g.setColour(track);
    g.fillRoundedRectangle(m, 3.0f);
    g.setColour(accent);
    g.fillRoundedRectangle(m.withWidth(m.getWidth() * song.masterVolume), 3.0f);
    g.setColour(text);
    g.setFont(Palette::fs(9.5f));
    g.drawText("Master", m.toNearestInt(), juce::Justification::centred);
    g.setColour(gridBar.withAlpha(0.5f));
    g.drawHorizontalLine(rulerH - 1, 0.0f, (float) w);
}

// A thin scroll indicator on the right edge when the tracks do not fit.
void TimelineComponent::paintScrollBar(juce::Graphics& g)
{
    const int maxS = maxScrollY();
    if (maxS <= 0)
        return;
    const auto track = scrollTrackRect();
    g.setColour(bg.withAlpha(0.55f));
    g.fillRect(track);
    g.setColour(dim.withAlpha(draggingScroll ? 0.85f : 0.5f));
    g.fillRoundedRectangle(scrollThumbRect().toFloat(), 3.0f);
}

void TimelineComponent::setFilterFromX(int t, int which, int x)
{
    const auto f = filterRect(t, which);
    if (onSetFilter)
        onSetFilter(t, which, juce::jlimit(0.0f, 1.0f, (float) (x - f.getX()) / (float) f.getWidth()));
}

void TimelineComponent::setVolumeFromX(int t, int x)
{
    const auto v = volumeRect(t);
    if (onSetVolume)
        onSetVolume(t, juce::jlimit(0.0f, 1.0f, (float) (x - v.getX()) / (float) v.getWidth()));
}

void TimelineComponent::seekTo(float x, double)
{
    // Fine grained: snap to the smallest step that is still about 2 pixels wide at the current zoom
    // (down to 1/32 beat); zooming in makes it finer. Holding Ctrl turns snapping off.
    double grid = 1.0;
    for (double g : { 1.0, 0.5, 0.25, 0.125, 0.0625, 0.03125 })
        if (g * ppb >= 2.0)
            grid = g;
    const double beat = xToBeat(x);
    const bool free = juce::ModifierKeys::currentModifiers.isCtrlDown();
    if (onSeek)
        onSeek(juce::jmax(0.0, free ? beat : std::round(beat / grid) * grid));
}

bool TimelineComponent::nearPlayhead(int x, int y) const
{
    return x >= headerW && y >= 0 && std::abs((float) x - beatToX(sequencer.getPositionBeats())) <= 6.0f;
}

int TimelineComponent::edgeAt(int x, int y, int& track, int& clip) const
{
    const int t = trackAt(y);
    if (x < headerW || t < 0 || t >= numTracks())
        return 0;
    const auto& clips = song.tracks[(size_t) t].clips;
    const int lane = laneAtY(t, y);
    for (int i = (int) clips.size(); --i >= 0;)
    {
        if (clips[(size_t) i].lane != lane)
            continue;
        const float x0 = beatToX(clips[(size_t) i].start), x1 = beatToX(clips[(size_t) i].start + clips[(size_t) i].length);
        if ((float) x < x0 - 4.0f || (float) x > x1 + 4.0f)
            continue;
        track = t;
        clip = i;
        if (std::abs((float) x - x1) <= 6.0f)  return 2;   // right edge wins on very short clips
        if (std::abs((float) x - x0) <= 6.0f)  return 1;
        return 0;
    }
    return 0;
}

void TimelineComponent::mouseMove(const juce::MouseEvent& e)
{
    int t = 0, c = 0;
    const bool resize = nearPlayhead(e.x, e.y) || (e.y >= rulerH && edgeAt(e.x, e.y, t, c) != 0);
    setMouseCursor(resize ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

// Clicking outside of any track: no clip and no track stays highlighted.
void TimelineComponent::deselectEverything()
{
    selectedClip = -1;
    extraSel.clear();
    if (armedTrack >= 0 && onToggleTrack)
        onToggleTrack(armedTrack);
    repaint();
}

juce::Rectangle<int> TimelineComponent::markerRect(int i, double beat) const
{
    const float tw = juce::Font(juce::FontOptions(Palette::fs(12.0f))).boldened().getStringWidthFloat(juce::String::fromUTF8(song.markers[(size_t) i].name.c_str()));
    return { (int) beatToX(beat), 3, juce::jlimit(22, 180, (int) tw + 12), rulerH - 7 };
}

int TimelineComponent::markerAt(int x, int y) const
{
    for (int i = (int) song.markers.size(); --i >= 0;)
        if (markerRect(i, song.markers[(size_t) i].beat).contains(x, y))
            return i;
    return -1;
}

void TimelineComponent::mouseDown(const juce::MouseEvent& e)
{
    if (renamingTrack >= 0 || renamingClip >= 0)
        commitRename();

    if (e.mods.isMiddleButtonDown())
    {
        // Middle mouse button: grab the timeline and move it around (sideways and up / down).
        panning = true;
        panViewStart = viewStart;
        panScrollY = scrollY;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }

    if (maxScrollY() > 0 && scrollTrackRect().contains(e.getPosition()))
    {
        // The scrollbar: grab the thumb, or click the track to jump there.
        const auto thumb = scrollThumbRect();
        scrollGrab = thumb.contains(e.getPosition()) ? e.y - thumb.getY() : thumb.getHeight() / 2;
        draggingScroll = true;
        const int range = viewportH() - thumb.getHeight();
        scrollY = range > 0 ? (e.y - scrollGrab - rulerH) * maxScrollY() / range : 0;
        clampScroll();
        repaint();
        return;
    }

    const int t = trackAt(e.y);
    downPos = e.getPosition();

    if (e.x >= headerW && e.y < rulerH)   // section markers live in the ruler
    {
        const int m = markerAt(e.x, e.y);
        if (m >= 0 && e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem(1, "Rename...");
            menu.addSeparator();
            menu.addItem(2, "Repeat section once more");
            menu.addItem(3, "Repeat section 2 more times");
            menu.addItem(4, "Repeat section 3 more times");
            menu.addItem(5, "Repeat section 7 more times");
            menu.addSeparator();
            menu.addItem(6, "Delete marker");
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea({ e.getScreenX(), e.getScreenY(), 1, 1 }),
                [this, m](int r)
                {
                    if (r == 1 && onRenameMarker) onRenameMarker(m);
                    else if (r >= 2 && r <= 5 && onRepeatSection) onRepeatSection(m, r == 5 ? 7 : r - 1);
                    else if (r == 6 && onDeleteMarker) onDeleteMarker(m);
                });
            return;
        }
        if (m >= 0)
        {
            markerDrag = m;
            markerDragBeat = song.markers[(size_t) m].beat;
            return;
        }
        if (e.mods.isPopupMenu())
        {
            const double beat = xToBeat((float) e.x);
            juce::PopupMenu menu;
            menu.addItem(1, "Add section marker here");
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea({ e.getScreenX(), e.getScreenY(), 1, 1 }),
                [this, beat](int r) { if (r == 1 && onAddMarker) onAddMarker(beat); });
            return;
        }
    }

    if (e.x >= headerW && t >= 0 && t < numTracks() && autoEdit(t) && !isCollapsed(t) && e.y >= rulerH)   // editing the volume line
    {
        auto pts = song.tracks[(size_t) t].volumeAuto;
        int hit = -1;
        for (int i = 0; i < (int) pts.size(); ++i)
            if (std::abs(beatToX(pts[(size_t) i].beat) - (float) e.x) <= 8.0f && std::abs(autoY(t, pts[(size_t) i].value) - (float) e.y) <= 8.0f)
                hit = i;
        if (hit >= 0 && (e.mods.isPopupMenu() || e.mods.isShiftDown()))
        {
            pts.erase(pts.begin() + hit);   // right-click or shift-click removes a point
            if (onSetAutomation) onSetAutomation(t, pts);
            return;
        }
        if (hit < 0 && e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem(1, "Clear volume line", !pts.empty());
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea({ e.getScreenX(), e.getScreenY(), 1, 1 }),
                [this, t](int r) { if (r == 1 && onSetAutomation && t < numTracks()) onSetAutomation(t, {}); });
            return;
        }
        if (hit < 0 && !e.mods.isPopupMenu())
        {
            AutoPoint p;
            p.beat = juce::jmax(0.0, xToBeat((float) e.x));
            if (!e.mods.isCtrlDown() && clipSnap > 0.0)
                p.beat = std::round(p.beat / clipSnap) * clipSnap;
            p.value = autoValueAt(t, (float) e.y);
            hit = 0;
            while (hit < (int) pts.size() && pts[(size_t) hit].beat < p.beat) ++hit;
            pts.insert(pts.begin() + hit, p);
            if (onSetAutomation) onSetAutomation(t, pts);
        }
        if (hit >= 0)
        {
            autoDragTrack = t;
            autoDragIdx = hit;
        }
        return;
    }

    if (e.x < headerW)
    {
        if (t < 0 && masterRect().expanded(2, 6).contains(e.getPosition()))
        {
            masterDrag = true;
            if (onSetMaster)
                onSetMaster(e.getNumberOfClicks() > 1 ? 1.0f
                            : juce::jlimit(0.0f, 1.0f, (float) (e.x - masterRect().getX()) / (float) masterRect().getWidth()));
            return;
        }
        if (t < 0 && e.y < rulerH && numTracks() < maxTracks)
        {
            if (onAddTrack) onAddTrack();
            return;
        }
        if (t < 0 || t >= numTracks())
        {
            if (e.y >= rulerH)
                deselectEverything();   // empty space below the tracks
            return;
        }

        if (!e.mods.isPopupMenu() && collapseRect(t).expanded(3).contains(e.getPosition()))
        {
            if (onSetCollapsed)
                onSetCollapsed(t, !isCollapsed(t));   // fold / unfold
            return;
        }

        if (!isCollapsed(t) && !e.mods.isPopupMenu() && laneHeight(t) >= 56 && envRect(t).contains(e.getPosition()))
        {
            if (onOpenEnv)
                onOpenEnv(t, envRect(t).translated(getScreenX(), getScreenY()));
            return;
        }

        if (!isCollapsed(t) && !e.mods.isPopupMenu() && arpRect(t).contains(e.getPosition()))
        {
            if (onToggleArp)
                onToggleArp(t);   // on / off
            return;
        }
        if (!isCollapsed(t) && !e.mods.isPopupMenu() && arpMoreRect(t).contains(e.getPosition()))
        {
            if (onOpenArp)
                onOpenArp(t, arpRect(t).getUnion(arpMoreRect(t)).translated(getScreenX(), getScreenY()));   // settings
            return;
        }

        if (!isCollapsed(t) && e.mods.isPopupMenu() && autoRect(t).contains(e.getPosition()))
        {
            juce::PopupMenu menu;
            menu.addItem(1, "Clear volume line", !song.tracks[(size_t) t].volumeAuto.empty());
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea({ e.getScreenX(), e.getScreenY(), 1, 1 }),
                [this, t](int r) { if (r == 1 && onSetAutomation && t < numTracks()) onSetAutomation(t, {}); });
            return;
        }

        if (!isCollapsed(t) && !e.mods.isPopupMenu() && autoRect(t).contains(e.getPosition()))
        {
            autoMode[t] = (autoMode[t] + 1) % 3;   // hidden -> shown -> editable -> hidden
            repaint();
            return;
        }

        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem(2, "Change instrument...");
            menu.addItem(3, "Rename");
            {
                juce::PopupMenu colours;
                colours.addItem(300, "Default", true, song.tracks[(size_t) t].colour < 0);
                colours.addSeparator();
                for (int k = 0; k < Palette::numSwatches; ++k)
                {
                    juce::PopupMenu::Item item(juce::String(juce::CharPointer_UTF8("\xe2\x97\x8f  ")) + Palette::swatchName(k));   // a coloured dot and the name
                    item.itemID = 301 + k;
                    item.colour = Palette::swatch(k);
                    item.isTicked = song.tracks[(size_t) t].colour == k;
                    colours.addItem(item);
                }
                menu.addSubMenu("Colour", colours);
            }

            // Adjust key: moves the whole track so that its detected key becomes the chosen one.
            const auto* names = Music::noteNames;
            int tonic = 0;
            bool isMinor = false;
            const auto& tr = song.tracks[(size_t) t];
            const bool hasKey = tr.instrument != Instrument::drums && detectTrackKey(tr, tonic, isMinor);
            juce::PopupMenu keys;
            if (hasKey)
            {
                keys.addSectionHeader(juce::String("Now: ") + names[tonic] + (isMinor ? " minor" : " major"));
                for (int mode = 0; mode < 2; ++mode)
                {
                    keys.addSeparator();
                    for (int k = 0; k < 12; ++k)
                        keys.addItem(100 + mode * 12 + k, juce::String(names[k]) + (mode == 0 ? " major" : " minor"),
                                     !(k == tonic && (mode == 1) == isMinor));
                }
            }
            menu.addSubMenu("Adjust key to...", keys, hasKey);

            // Octave shifts; only offered when every note still fits into the MIDI range.
            int lo = 127, hi = 0;
            for (const auto& c : tr.clips)
                for (const auto& n : c.notes) { lo = juce::jmin(lo, n.pitch); hi = juce::jmax(hi, n.pitch); }
            const bool hasNotes = hi >= lo;
            juce::PopupMenu octaves;
            for (int o : { 2, 1, -1, -2 })
                octaves.addItem(200 + o + 2, juce::String(o > 0 ? "Up " : "Down ") + juce::String(std::abs(o)) + (std::abs(o) == 1 ? " octave" : " octaves"),
                                hasNotes && lo + o * 12 >= 0 && hi + o * 12 <= 127);
            menu.addSubMenu("Transpose octave", octaves, hasNotes && tr.instrument != Instrument::drums);
            menu.addSeparator();
            menu.addItem(4, "Add lane\tCtrl+L", !isCollapsed(t) && laneCountOf(tr) < 16);
            {
                juce::PopupMenu lanes;
                const int nl = laneCountOf(tr);
                for (int l = 0; l < nl; ++l)
                {
                    int count = 0;
                    for (const auto& c : tr.clips) count += c.lane == l ? 1 : 0;
                    lanes.addItem(500 + l, "Lane " + juce::String(l + 1) + (count > 0 ? "  (" + juce::String(count) + (count == 1 ? " clip" : " clips") + " deleted too)" : "  (empty)"));
                }
                menu.addSubMenu("Delete lane", lanes, nl > 1 && !isCollapsed(t));
            }
            menu.addItem(1, "Delete track", numTracks() > 1);
            menu.showMenuAsync(juce::PopupMenu::Options(), [this, t, tonic, isMinor](int result)
            {
                if (result >= 500 && result < 520)
                {
                    if (onDeleteLane)
                        onDeleteLane(t, result - 500);
                    return;
                }
                if (result >= 300 && result < 310)
                {
                    if (onSetTrackColour)
                        onSetTrackColour(t, result == 300 ? -1 : result - 301);
                    return;
                }
                if (result >= 200 && result < 210)
                {
                    if (onTransposeTrack)
                        onTransposeTrack(t, (result - 202) * 12);
                    return;
                }
                if (result >= 100)
                {
                    // Compare keys through their major equivalent (A minor = C major), then take the shortest move.
                    const int from = isMinor ? (tonic + 3) % 12 : tonic;
                    const int idx = result - 100;
                    const int to = idx >= 12 ? (idx - 12 + 3) % 12 : idx;
                    int shift = ((to - from) % 12 + 12) % 12;
                    if (shift > 6) shift -= 12;
                    if (onTransposeTrack)
                        onTransposeTrack(t, shift);
                    return;
                }
                if (result == 1 && onDeleteTrack)         onDeleteTrack(t);
                else if (result == 2 && onPickInstrument) onPickInstrument(t);
                else if (result == 3)                     beginRename(t);
                else if (result == 4 && onAddLane)        onAddLane(t);
            });
            return;
        }

        if (soloRect(t).contains(e.getPosition()))
        {
            if (onSetSolo)
                onSetSolo(t, !soloed[t]);
        }
        else if (muteRect(t).contains(e.getPosition()))
        {
            if (onSetMute)
                onSetMute(t, !song.tracks[(size_t) t].mute);
        }
        else if (showFilters(t) && toneRect(t).contains(e.getPosition()))
        {
            if (onOpenTone)
                onOpenTone(t, toneRect(t).translated(getScreenX(), getScreenY()));
        }
        else if (laneHeight(t) >= 56 && fxRect(t).contains(e.getPosition()))
        {
            if (onSelect) onSelect(t, -1);
            if (onPickEffect) onPickEffect(t);
        }
        else if (laneHeight(t) >= 56 && instrumentRect(t).contains(e.getPosition()))
        {
            if (onSelect) onSelect(t, -1);
            if (onPickInstrument) onPickInstrument(t);
        }
        else
        {
            headerDownT = t;   // a click selects (see mouseUp); dragging the header moves the track; holding it solos the track
            headerDownY = e.y;
            headerDragging = false;
            headerLongFired = false;
            holdCancelled = false;
            downOnEmpty = false;
            headerDownMs = juce::Time::getMillisecondCounter();
            headerDropIdx = t;
        }
        repaint();
        return;
    }

    if (e.y < rulerH || nearPlayhead(e.x, e.y))
    {
        draggingHead = true;
        seekTo((float) e.x, e.y < rulerH ? 1.0 : 0.25);
        return;
    }

    if (t < 0 || t >= numTracks())
    {
        deselectEverything();   // clicked outside of any track
        return;
    }

    // Shift+click: add a clip to the highlighted ones, or take it out again.
    if (e.mods.isShiftDown() && !e.mods.isPopupMenu() && t >= 0 && t < numTracks())
    {
        const auto& cl = song.tracks[(size_t) t].clips;
        const int lane = laneAtY(t, e.y);
        const double beat = xToBeat((float) e.x);
        for (int i = (int) cl.size(); --i >= 0;)
            if (cl[(size_t) i].lane == lane && beat >= cl[(size_t) i].start && beat < cl[(size_t) i].start + cl[(size_t) i].length)
            {
                if (isSelected(t, i))
                {
                    if (t == selectedClipTrack && i == selectedClip)
                    {
                        if (!extraSel.empty())
                        {
                            selectedClipTrack = extraSel.back().first;
                            selectedClip = extraSel.back().second;
                            extraSel.pop_back();
                        }
                        else
                            selectedClip = -1;
                    }
                    else
                        extraSel.erase(std::remove(extraSel.begin(), extraSel.end(), std::make_pair(t, i)), extraSel.end());
                }
                else
                {
                    if (selectedClip >= 0)
                        extraSel.emplace_back(selectedClipTrack, selectedClip);
                    selectedClipTrack = t;
                    selectedClip = i;
                }
                if (onSelect)
                    onSelect(selectedClipTrack, selectedClip);
                repaint();
                return;
            }
    }

    const int prevClipTrack = selectedClipTrack, prevClip = selectedClip;
    const auto savedExtra = extraSel;
    extraSel.clear();   // a plain click starts a new selection ...
    dragGroup = groupMoving = false;
    groupDelta = 0.0;
    collapseTrack = collapseClip = -1;
    toggleOnUp = false;
    selectedClip = -1;
    dragClip = -1;
    dragMoving = false;
    trimMode = 0;
    {
        int et = 0, ec = 0;
        if (const int edge = edgeAt(e.x, e.y, et, ec))
        {
            const auto& cl = song.tracks[(size_t) et].clips[(size_t) ec];
            trimMode = edge;
            trimStart = cl.start;
            trimEnd = cl.start + cl.length;
            dragTrack = et;
            dragClip = ec;
            selectedClipTrack = et;
            selectedClip = ec;
            toggleOnUp = prevClip == ec && prevClipTrack == et;
            if (onSelect)
                onSelect(et, ec);
            repaint();
            return;
        }
    }
    if (t >= 0 && t < numTracks())
    {
        selectedClipTrack = t;
        const auto& clips = song.tracks[(size_t) t].clips;
        const double beat = xToBeat((float) e.x);
        const int lane = laneAtY(t, e.y);
        for (int i = (int) clips.size(); --i >= 0;)
            if (clips[(size_t) i].lane == lane && beat >= clips[(size_t) i].start && beat < clips[(size_t) i].start + clips[(size_t) i].length)
            {
                selectedClip = i;
                dragTrack = t;
                dragClip = i;
                dragGrab = beat - clips[(size_t) i].start;
                ghostTrack = t;
                ghostStart = clips[(size_t) i].start;
                ghostLane = clips[(size_t) i].lane;
                // ... unless the click is on one of several highlighted clips: they stay and move together.
                if (!savedExtra.empty())
                {
                    std::vector<std::pair<int, int>> prevSel = savedExtra;
                    if (prevClip >= 0) prevSel.emplace_back(prevClipTrack, prevClip);
                    if (std::find(prevSel.begin(), prevSel.end(), std::make_pair(t, i)) != prevSel.end())
                    {
                        extraSel.clear();
                        for (const auto& p : prevSel)
                            if (p != std::make_pair(t, i)) extraSel.push_back(p);
                        dragGroup = true;
                        groupGrab = beat;
                        collapseTrack = t;
                        collapseClip = i;
                        dragClip = -1;   // the single-clip drag stays off
                    }
                }
                break;
            }
        toggleOnUp = selectedClip >= 0 && prevClip == selectedClip && prevClipTrack == t;
        if (selectedClip < 0)
        {
            // Empty space on a track: a click selects the track (or takes its highlight away), see mouseUp; holding it solos the track.
            headerDownT = t;
            headerDownY = e.y;
            headerDragging = false;
            headerLongFired = false;
            holdCancelled = false;
            downOnEmpty = true;
            headerDownLane = laneAtY(t, e.y);
            emptyPrevClip = prevClip;
            headerDropIdx = t;
            headerDownMs = juce::Time::getMillisecondCounter();
            repaint();
            return;
        }
        if (onSelect)
            onSelect(t, selectedClip);
        if (e.mods.isPopupMenu() && selectedClip >= 0 && onClipMenu)
        {
            dragClip = -1;
            dragMoving = false;
            onClipMenu();
        }
    }
    repaint();
}

void TimelineComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.x >= headerW && e.y < rulerH)
        if (const int m = markerAt(e.x, e.y); m >= 0)
        {
            if (onRenameMarker) onRenameMarker(m);
            return;
        }

    if (e.x < headerW)
    {
        const int t = trackAt(e.y);
        if (t < 0 || t >= numTracks())
            return;
        if (nameRect(t).contains(e.getPosition()))
            beginRename(t);
        return;
    }

    // Double-click on a clip's title bar: rename the clip.
    if (e.y >= rulerH && e.x >= headerW)
    {
        const int t = trackAt(e.y);
        if (t >= 0 && t < numTracks() && !isCollapsed(t))
        {
            const auto& cl = song.tracks[(size_t) t].clips;
            const int lane = laneAtY(t, e.y);
            const double beat = xToBeat((float) e.x);
            for (int i = (int) cl.size(); --i >= 0;)
                if (cl[(size_t) i].lane == lane && beat >= cl[(size_t) i].start && beat < cl[(size_t) i].start + cl[(size_t) i].length
                    && e.y < clipTop(t, lane) + 14)
                {
                    beginRenameClip(t, i);
                    return;
                }
        }
    }

    if (e.y >= rulerH && selectedClip >= 0 && onOpenClip)
        onOpenClip();
}

void TimelineComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (headerDownT >= 0)
    {
        if (downOnEmpty)
        {
            if (std::abs(e.y - headerDownY) > 6 || e.getDistanceFromDragStartX() > 6 || e.getDistanceFromDragStartX() < -6)
                holdCancelled = true;   // moved: no longer a hold
            return;
        }
        if (headerDragging || std::abs(e.y - headerDownY) > 6)
        {
            headerDragging = true;
            int idx = trackAt(e.y);
            headerDropIdx = idx < 0 ? (e.y < rulerH ? 0 : numTracks() - 1) : idx;
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            repaint();
        }
        return;
    }
    if (panning)
    {
        viewStart = juce::jmax(minViewStart, panViewStart - e.getDistanceFromDragStartX() / ppb);
        scrollY = panScrollY - e.getDistanceFromDragStartY();
        clampScroll();
        repaint();
        return;
    }
    if (draggingScroll)
    {
        const int range = viewportH() - scrollThumbRect().getHeight();
        scrollY = range > 0 ? (e.y - scrollGrab - rulerH) * maxScrollY() / range : 0;
        clampScroll();
        repaint();
        return;
    }
    if (markerDrag >= 0)
    {
        markerDragBeat = std::max(0.0, std::round(xToBeat((float) e.x) * 4.0) / 4.0);
        repaint(headerW, 0, getWidth() - headerW, getHeight());
        return;
    }

    if (autoDragTrack >= 0 && autoDragTrack < numTracks())
    {
        auto pts = song.tracks[(size_t) autoDragTrack].volumeAuto;
        if (autoDragIdx >= 0 && autoDragIdx < (int) pts.size())
        {
            auto& p = pts[(size_t) autoDragIdx];
            double beat = juce::jmax(0.0, xToBeat((float) e.x));
            if (!e.mods.isCtrlDown() && clipSnap > 0.0)
                beat = std::round(beat / clipSnap) * clipSnap;
            if (autoDragIdx > 0)
                beat = juce::jmax(beat, pts[(size_t) autoDragIdx - 1].beat);   // points keep their order
            if (autoDragIdx + 1 < (int) pts.size())
                beat = juce::jmin(beat, pts[(size_t) autoDragIdx + 1].beat);
            p.beat = beat;
            p.value = autoValueAt(autoDragTrack, (float) e.y);
            if (onSetAutomation) onSetAutomation(autoDragTrack, pts);
        }
        return;
    }
    if (masterDrag)
    {
        if (onSetMaster)
            onSetMaster(juce::jlimit(0.0f, 1.0f, (float) (e.x - masterRect().getX()) / (float) masterRect().getWidth()));
        return;
    }
    if (volumeDragTrack >= 0)
    {
        setVolumeFromX(volumeDragTrack, e.x);
        return;
    }
    if (filterDragTrack >= 0)
    {
        setFilterFromX(filterDragTrack, filterDragWhich, e.x);
        return;
    }

    if (trimMode != 0)
    {
        const double beat = std::round(xToBeat((float) e.x) / clipSnap) * clipSnap;   // snaps like the piano roll, at least one beat long
        if (trimMode == 1) trimStart = juce::jlimit(0.0, trimEnd - 1.0, beat);
        else               trimEnd = juce::jmax(trimStart + 1.0, beat);
        if (dragTrack >= 0 && dragTrack < numTracks() && dragClip >= 0 && dragClip < (int) song.tracks[(size_t) dragTrack].clips.size())
        {
            const double s0 = trimStart, e0 = trimEnd;
            clampClipExtent(song.tracks[(size_t) dragTrack].clips, dragClip, trimStart, trimEnd);
            if (trimEnd - trimStart < 1.0) { trimStart = s0 == trimStart ? trimStart : trimEnd - 1.0; trimEnd = e0 == trimEnd ? trimEnd : trimStart + 1.0; }
        }
        repaint();
        return;
    }

    if (dragGroup && e.mouseWasDraggedSinceMouseDown() && downPos.getDistanceFrom(e.getPosition()) > 4)
    {
        groupMoving = true;
        double minStart = 1.0e18;
        for (const auto& sel : allSelected())
            if (sel.first < numTracks() && sel.second < (int) song.tracks[(size_t) sel.first].clips.size())
                minStart = juce::jmin(minStart, song.tracks[(size_t) sel.first].clips[(size_t) sel.second].start);
        groupDelta = std::round((xToBeat((float) e.x) - groupGrab) / clipSnap) * clipSnap;
        groupDelta = juce::jmax(groupDelta, -minStart);   // nothing moves before the song start
        repaint();
        return;
    }

    if (dragClip >= 0 && e.mouseWasDraggedSinceMouseDown() && downPos.getDistanceFrom(e.getPosition()) > 4)
    {
        dragMoving = true;
        ghostStart = juce::jmax(0.0, std::round((xToBeat((float) e.x) - dragGrab) / clipSnap) * clipSnap);   // snaps like the piano roll
        ghostTrack = juce::jlimit(0, numTracks() - 1, trackAt(e.y));
        ghostLane = laneAtY(ghostTrack, e.y);   // dropping on a lower take lane moves the clip there
        if (dragTrack < numTracks() && dragClip < (int) song.tracks[(size_t) dragTrack].clips.size())
        {
            const auto& dragged = song.tracks[(size_t) dragTrack].clips[(size_t) dragClip];
            // Alt: a clip that fits into a bar snaps to the start of the nearest bar (its rhythm slot).
            if (e.mods.isAltDown() && dragged.length <= song.barBeats() + 1.0e-9)
                ghostStart = juce::jmax(0.0, std::round(ghostStart / song.barBeats()) * song.barBeats());
            const double wanted = ghostStart;
            const int ignore = ghostTrack == dragTrack ? dragClip : -1;
            ghostStart = freeClipStart(song.tracks[(size_t) ghostTrack].clips, wanted, dragged.length, ignore, false, ghostLane);   // never on top of a clip of the same lane
            // A lane change only counts if the clip fits there as dropped; otherwise it would jump far away: it stays on its own lane.
            if (ghostTrack == dragTrack && ghostLane != dragged.lane && std::abs(ghostStart - wanted) > 1.0e-9)
            {
                ghostLane = dragged.lane;
                ghostStart = freeClipStart(song.tracks[(size_t) ghostTrack].clips, wanted, dragged.length, ignore, false, ghostLane);
            }
        }
        repaint();
        return;
    }

    if (draggingHead)
        seekTo((float) e.x, e.mouseDownPosition.y < rulerH ? 1.0 : 0.25);
}

void TimelineComponent::mouseUp(const juce::MouseEvent& e)
{
    if (headerDownT >= 0)
    {
        const int from = headerDownT, to = headerDropIdx;
        const bool moved = headerDragging;
        const bool longPress = headerLongFired;
        const bool onEmpty = downOnEmpty;
        downOnEmpty = false;
        headerLongFired = false;
        headerDownT = headerDropIdx = -1;
        headerDragging = false;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        if (longPress)
        {
            // the hold already soloed the track
        }
        else if (moved)
        {
            if (to != from && to >= 0 && to < numTracks() && onMoveTrack)
                onMoveTrack(from, to);
        }
        else if (from < numTracks() && onEmpty)
        {
            if (emptyPrevClip < 0 && from == armedTrack && onToggleTrack)
                onToggleTrack(from);   // empty space on the highlighted track: take the highlight away
            else if (onSelect)
                onSelect(from, -1);
        }
        else if (from < numTracks())
        {
            // (a highlighted clip stays highlighted: clip and track are highlighted independently)
            if (from == armedTrack && onToggleTrack)
                onToggleTrack(from);   // clicking the highlighted track again takes the highlight away
            else if (onSelect)
                onSelect(from, -1);
        }
        repaint();
        return;
    }
    if (panning)
    {
        panning = false;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }
    if (draggingScroll)
    {
        draggingScroll = false;
        repaint();
        return;
    }
    if (markerDrag >= 0)
    {
        const int m = markerDrag;
        const double beat = markerDragBeat;
        markerDrag = -1;
        if (m < (int) song.markers.size() && std::abs(beat - song.markers[(size_t) m].beat) > 1.0e-9 && e.mouseWasDraggedSinceMouseDown())
        {
            if (onMoveMarker) onMoveMarker(m, beat);
        }
        else if (m < (int) song.markers.size() && onSeek)
            onSeek(song.markers[(size_t) m].beat);   // a click on a flag jumps there
        repaint();
        return;
    }

    if (dragGroup)
    {
        if (groupMoving && groupDelta != 0.0 && onMoveClips)
            onMoveClips(allSelected(), groupDelta);
        else if (!groupMoving && !e.mods.isPopupMenu() && e.getNumberOfClicks() == 1 && collapseClip >= 0)
        {
            extraSel.clear();   // a plain click on one of several highlighted clips keeps just that one
            selectedClipTrack = collapseTrack;
            selectedClip = collapseClip;
            if (onSelect)
                onSelect(selectedClipTrack, selectedClip);
        }
        dragGroup = groupMoving = false;
        groupDelta = 0.0;
        toggleOnUp = false;
        repaint();
        return;
    }

    // Clicking the highlighted clip again takes the highlight away.
    if (toggleOnUp && !e.mods.isPopupMenu() && !e.mouseWasDraggedSinceMouseDown() && e.getNumberOfClicks() == 1 && selectedClip >= 0)
    {
        selectedClip = -1;
        deselectingClip = true;   // the track is not highlighted by this
        if (onSelect)
            onSelect(selectedClipTrack, -1);
        deselectingClip = false;
    }
    toggleOnUp = false;

    autoDragTrack = -1;
    autoDragIdx = -1;
    volumeDragTrack = -1;
    masterDrag = false;
    filterDragTrack = -1;
    draggingHead = false;

    if (trimMode != 0)
    {
        if (dragTrack >= 0 && dragTrack < numTracks() && dragClip >= 0 && dragClip < (int) song.tracks[(size_t) dragTrack].clips.size())
        {
            const auto& cl = song.tracks[(size_t) dragTrack].clips[(size_t) dragClip];
            if ((trimStart != cl.start || trimEnd != cl.start + cl.length) && onTrimClip)
                onTrimClip(dragTrack, dragClip, trimStart, trimEnd);
        }
        trimMode = 0;
        dragClip = -1;
        repaint();
        return;
    }

    if (dragMoving && dragClip >= 0 && dragTrack < numTracks() && dragClip < (int) song.tracks[(size_t) dragTrack].clips.size())
    {
        const double oldStart = song.tracks[(size_t) dragTrack].clips[(size_t) dragClip].start;
        const int oldLane = song.tracks[(size_t) dragTrack].clips[(size_t) dragClip].lane;
        if ((ghostTrack != dragTrack || ghostStart != oldStart || ghostLane != oldLane) && onMoveClip)
            onMoveClip(dragTrack, dragClip, ghostTrack, ghostStart, ghostLane);
    }
    dragMoving = false;
    dragClip = -1;
    repaint();
}

void TimelineComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCtrlDown())
    {
        const double anchor = xToBeat((float) e.x);
        ppb = juce::jlimit(minPpb, 240.0, ppb * (1.0 + wheel.deltaY * 0.5));
        viewStart = juce::jmax(minViewStart, anchor - (e.x - headerW) / ppb);
    }
    else if (e.x < headerW || e.x >= getWidth() - scrollBarW || e.mods.isShiftDown())   // over the track headers (or with Shift): scroll the tracks up and down
    {
        scrollY -= (int) (wheel.deltaY * 120.0f);
        clampScroll();
    }
    else
    {
        const float d = wheel.deltaX != 0.0f ? -wheel.deltaX : wheel.deltaY;
        viewStart = juce::jmax(minViewStart, viewStart - d * 8.0);
    }
    repaint();
}
