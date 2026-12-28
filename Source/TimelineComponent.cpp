#include "TimelineComponent.h"
#include "../engine/SongEdit.h"
#include "Palette.h"
#include "DrumIcons.h"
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
    // The lane / header tint of "different colour per track": the colour's hue at a fixed, dark brightness, so every track stays
    // dark like the plain lanes and only the hue tells them apart (pink does not come out stronger than blue).
    juce::Colour laneTint(juce::Colour c, float alpha)
    {
        return juce::Colour::fromHSV(c.getHue(), juce::jmin(1.0f, c.getSaturation() * 1.3f), 0.36f, alpha);
    }

    struct ClipStyle
    {
        float fill, outline, titleBar, titleText, notes, decoration;

        ClipStyle(bool selected, bool muted, bool lit, bool beingMoved, bool vivid = false)
        {
            const float moved = beingMoved ? 0.4f : 1.0f;
            const float muteFade = muted ? 0.4f : 1.0f;
            const float dimmed = lit ? 1.0f : 0.75f;       // tracks that are not highlighted are dimmed
            const float all = muteFade * moved * dimmed;
            fill       = selected ? 0.42f : vivid ? (lit ? 0.2f : 0.15f) * all : (lit ? 0.12f : 0.08f) * all;
            outline    = muted ? 0.7f * all : moved * (lit ? 0.85f : 0.7f);   // unmuted tracks get a firmer outline
            titleBar   = 0.45f * (lit ? 1.0f : 0.85f) * muteFade;   // (darker than before)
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

void TimelineComponent::refreshSqueezed()
{
    std::vector<Squeezed> now;
    for (const auto& sc : song.sections)
        if (sc.collapsed && sc.end > sc.start)
            now.push_back({ sc.start, sc.end });
    std::sort(now.begin(), now.end(), [](const Squeezed& a, const Squeezed& b) { return a.s < b.s; });
    std::vector<Squeezed> merged;
    for (const auto& r : now)
        if (!merged.empty() && r.s <= merged.back().e) merged.back().e = std::max(merged.back().e, r.e);
        else merged.push_back(r);
    bool same = merged.size() == squeezed.size();
    for (size_t i = 0; same && i < merged.size(); ++i)
        same = merged[i].s == squeezed[i].s && merged[i].e == squeezed[i].e;
    if (same)
        return;
    const double atView = unwarp(viewStart);   // keep the same time at the left edge
    squeezed = std::move(merged);
    viewStart = juce::jmax(minViewStart, warp(atView));
}

void TimelineComponent::scrollToPlayhead()
{
    const double beat = sequencer.getPositionBeats();
    const double visible = (getWidth() - headerW) / ppb;
    if (warp(beat) < viewStart || warp(beat) > viewStart + visible - 0.5)
        viewStart = juce::jmax(minViewStart, warp(std::floor(beat / song.barBeats()) * song.barBeats() - song.barBeats()));   // one bar of context before it
    repaint();
}

void TimelineComponent::showBeat(double beat)
{
    const double visible = (getWidth() - headerW) / ppb;
    if (warp(beat) < viewStart || warp(beat) > viewStart + visible - 0.5)
        viewStart = juce::jmax(minViewStart, warp(std::floor(beat / song.barBeats()) * song.barBeats() - song.barBeats()));
    repaint();
}

void TimelineComponent::followPlayhead()
{
    // Only with "Follow line" on; otherwise the view never moves by itself (scroll with the mouse wheel).
    if (!followHead || !sequencer.isPlaying() || isMouseButtonDown(true))
        return;
    const double visible = (getWidth() - headerW) / ppb;
    const double wanted = juce::jmax(minViewStart, warp(juce::jmax(0.0, playheadBeat())) - visible * 0.5);
    const double snapped = juce::jmax(minViewStart, std::round(wanted * ppb) / ppb);   // whole pixels
    if (std::abs(snapped - viewStart) * ppb < 0.5)
        return;
    viewStart = snapped;
    repaint();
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
    const int lane = cl.lane;
    const int x = juce::jmax((int) beatToX(cl.start) + 3, headerW + 3);
    nameEditor.setFont(juce::FontOptions(Palette::fs(11.0f)));
    nameEditor.setBounds(x, clipTop(t, lane) - 1, juce::jmax(90, juce::jmin(220, (int) wpx(cl.start, cl.length) - 6)), 16);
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

// How brightly a note is lit at beat `head` (0..1). With an arpeggiator it lights when the arpeggiator plays it and fades out.
float TimelineComponent::noteLevel(int track, int clip, int pitch, double start, double length, double head) const
{
    const bool arp = arpAffects(song.tracks[(size_t) track], clip);
    const double fadeBeats = arp ? engine::Core::arpFadeSeconds * song.bpm / 60.0 : 0.0;
    if (head < start || head >= start + length + fadeBeats)
        return 0.0f;
    return arp ? sequencer.arpLevel(track, pitch, latencySeconds ? latencySeconds() : 0.0) : 1.0f;
}

float TimelineComponent::trackActivity(int t)
{
    if (!sequencer.isPlaying() || t < 0 || t >= numTracks() || song.tracks[(size_t) t].mute)
        return 0.0f;
    // (not playheadBeat(): asked once per pad, that would pull the smoothed position line towards the raw one)
    const double latency = latencySeconds ? juce::jlimit(0.0, 0.3, latencySeconds()) : 0.0;
    const double head = countdown > 0 ? liveStart : sequencer.getSmoothPositionBeats() - latency * song.bpm / 60.0;
    float level = 0.0f;
    const auto& clips = song.tracks[(size_t) t].clips;
    for (int i = 0; i < (int) clips.size(); ++i)
    {
        const auto& clip = clips[(size_t) i];
        if (head < clip.start || head >= clip.start + clip.length || !clipSounds(t, i))
            continue;
        const bool arp = arpAffects(song.tracks[(size_t) t], i);
        forEachClipNote(clip, [&](double ns, double nlen, const Note& note)
        {
            if (note.muted || (noteLooping && !note.looped))
                return;
            if (arp)
                level = juce::jmax(level, noteLevel(t, i, note.pitch, ns, nlen, head));
            else if (const double window = juce::jmin(nlen, 0.5); head >= ns && head < ns + window)
                level = juce::jmax(level, (float) (1.0 - 0.6 * (head - ns) / window));   // strongest at the start of the note
        });
    }
    return level;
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
        const double now = waveMs * 0.001;   // (so the strip around the position line matches the rest of the wave)
        const float x0 = (float) headerW, x1 = (float) getWidth();
        for (int t = 0; t < numTracks() && t < maxTracks; ++t)
        {
            if (isCollapsed(t))
                continue;
            const auto c = Palette::trackColour(effectiveColour(song.tracks[(size_t) t]));
            for (int lane = 0; lane < laneCount(t) && lane < maxLanesShown; ++lane)
            {
                const float pl = drawnPulse[t][lane];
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

    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    const bool waveFrame = nowMs - waveMs >= 48.0;   // (each redraw covers a track's whole width)
    if (waveFrame)
        waveMs = nowMs;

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
                forEachClipNote(clip, [&](double ns, double nlen, const Note& n) { if (ns + nlen > head && !(noteLooping && !n.looped)) laneAudible[lane] = true; });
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
        waveDirty[t] = waveDirty[t] || any;
        if (waveFrame && waveDirty[t])
        {
            std::copy(std::begin(pulse[t]), std::end(pulse[t]), std::begin(drawnPulse[t]));
            overlay.repaint(headerW, laneTop(t), getWidth() - headerW, blockH(t));
            waveDirty[t] = any;   // (once more after it has died away, to wipe it)
        }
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
    followPlayhead();   // (every screen refresh: smooth scrolling)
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
    if (sequencer.isRecording() || showLive || countdown > 0)
        return true;   // recording: the take grows
    if (!sequencer.isPlaying())   // stopped: often, but a slow redraw must leave time for the mouse and keys
        return juce::Time::getMillisecondCounterHiRes() - paintEndMs >= 3.0 * paintMs;
    for (int p = 0; p < 128; ++p)
        if (sequencer.isNoteHeld(p))
            return true;   // a held key grows a note

    // Playing: a lane only changes when one of its notes starts or ends sounding; then only that lane is redrawn.
    const double head = playheadBeat();   // what is heard now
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
                forEachClipNote(clip, [&](double ns, double nlen, const Note& n)
                {
                    if (const float level = noteLooping && !n.looped ? 0.0f : noteLevel(t, ci, n.pitch, ns, nlen, head); level > 0.0f)
                        sig = (sig ^ (juce::uint64) ((ci * 7919 + idx) * 16 + (int) (level * 8.0f))) * 1099511628211ull;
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
    refreshSqueezed();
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
        const double began = juce::Time::getMillisecondCounterHiRes();   // (only redraws count, not copying the image)
        {
            juce::Graphics cg(cache);
            cg.addTransform(juce::AffineTransform::scale(scale));
            cg.reduceClipRegion(dirty);
            dirty.clear();
            paintContent(cg);
        }
        paintEndMs = juce::Time::getMillisecondCounterHiRes();
        paintMs = paintEndMs - began;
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
        if (vividClips)   // "different colour per track": the empty lane carries the track's colour too
        {
            g.setColour(laneTint(Palette::trackColour(effectiveColour(song.tracks[(size_t) t])), lit(t) ? 0.124f : 0.11f));
            g.fillRect(headerW, laneTop(t), w - headerW, blockH(t));
        }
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

        const auto first = (juce::int64) std::floor(unwarp(viewStart));
        const auto last = (juce::int64) std::ceil(xToBeat((float) w));
        const double barLen = song.barBeats();
        const int labelStep = juce::jmax(1, (int) std::ceil(36.0 / (barLen * ppb)));   // keep bar numbers from overlapping
        g.setFont(Palette::fs(12.0f));
        // Finer grid (see grid()) between the beats when there is room for it.
        if (grid() < 1.0 && grid() * ppb >= 7.0)
        {
            g.setColour(gridSub.withAlpha(juce::jmap(juce::jlimit(7.0f, 18.0f, (float) (grid() * ppb)), 7.0f, 18.0f, 0.12f, 0.45f)));   // fainter the closer the lines get
            for (double b = (double) first; b <= (double) last; b += grid())
                if (std::abs(b - std::round(b)) > 1.0e-6)
                    g.drawVerticalLine((int) beatToX(b), (float) rulerH, (float) getHeight());
        }

        for (auto b = first; b <= last; ++b)
        {
            const float x = beatToX((double) b);
            if (std::abs(std::fmod((double) b, barLen)) < 1.0e-6 || ppb < 10.0)
                continue;   // bars are drawn below; zoomed far out: bar lines only
            g.setColour(gridBeat.withAlpha(juce::jmap(juce::jlimit(10.0f, 32.0f, (float) ppb), 10.0f, 32.0f, 0.1f, 0.4f)));   // the grid stays in the background (more so when zoomed out)
            g.drawVerticalLine((int) x, (float) rulerH, (float) getHeight());
        }
        for (auto k = (juce::int64) std::floor((double) first / barLen); (double) k * barLen <= (double) last; ++k)
        {
            if (k < 0)
                continue;
            const float x = beatToX((double) k * barLen);
            g.setColour(gridBar.withAlpha(juce::jmap(juce::jlimit(24.0f, 90.0f, (float) (barLen * ppb)), 24.0f, 90.0f, 0.25f, 0.6f)));
            g.drawVerticalLine((int) x, 0.0f, (float) getHeight());
            bool hidden = false;   // inside a collapsed block: no numbers, they would pile up at its edge
            for (const auto& r : squeezed)
                hidden = hidden || ((double) k * barLen >= r.s - 1.0e-9 && (double) k * barLen < r.e - 1.0e-9);
            if (hidden)
                continue;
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
        const double heard = playheadBeat();   // notes light up when they are heard, not when the engine renders them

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
                const int lane = isCollapsed(t) ? 0 : clip.lane;   // a folded track: the clips of all lanes in its one row, as a sign of what is there
                if (inCollapsedSection(t, clip))
                    continue;   // a collapsed section shows one block instead (drawn below)
                const float x0 = beatToX(clip.start), x1 = beatToX(clip.start + clip.length);
                const juce::Rectangle<float> r(x0, (float) clipTop(t, lane), x1 - x0, (float) clipRowH(t, lane) - 3.0f);
                if (!g.getClipBounds().toFloat().intersects(r.expanded(4.0f)))
                    continue;   // outside the part being redrawn
                const bool selected = isSelected(t, i);
                const bool beingMoved = dragMoving && t == dragTrack && i == dragClip;
                const ClipStyle style(selected, song.tracks[(size_t) t].mute || clipSilent(song.tracks[(size_t) t], clip), lit(t), beingMoved, vividClips);

                const auto tc = Palette::trackColour(effectiveColour(song.tracks[(size_t) t]));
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
                    if (clipSolo.first == t && clipSolo.second == i && bar.getWidth() > 30.0f)
                    {
                        const auto sb = juce::Rectangle<float>(bar.getRight() - 14.0f, bar.getY() + 1.5f, 11.0f, 10.0f);
                        g.setColour(accent);
                        g.fillRoundedRectangle(sb, 2.0f);
                        g.setColour(bg);
                        g.setFont(juce::Font(juce::FontOptions(Palette::fs(9.0f), juce::Font::bold)));
                        g.drawText("S", sb.toNearestInt(), juce::Justification::centred);
                        g.setColour(text.withAlpha(style.titleText));
                        g.setFont(juce::Font(juce::FontOptions(Palette::fs(10.5f), juce::Font::bold)));
                    }
                    float nameRight = bar.getRight();
                    float soloRoom = clipSolo.first == t && clipSolo.second == i ? 14.0f : 0.0f;
                    if (std::find(loopClips.begin(), loopClips.end(), std::pair<int, int> { t, i }) != loopClips.end() && bar.getWidth() > 60.0f)
                    {
                        const auto lb = juce::Rectangle<float>(bar.getRight() - 35.0f - soloRoom, bar.getY() + 1.5f, 32.0f, 10.0f);
                        g.setColour(accent);
                        g.fillRoundedRectangle(lb, 2.0f);
                        g.setColour(bg);
                        g.setFont(juce::Font(juce::FontOptions(Palette::fs(8.5f), juce::Font::bold)));
                        g.drawText("LOOP", lb.toNearestInt(), juce::Justification::centred);
                        g.setColour(text.withAlpha(style.titleText));
                        g.setFont(juce::Font(juce::FontOptions(Palette::fs(10.5f), juce::Font::bold)));
                        nameRight = lb.getX();
                        soloRoom = bar.getRight() - lb.getX();   // (the ARP label goes left of it)
                    }
                    if (clip.over.ownArp && clip.over.arp.on && bar.getWidth() > 60.0f)   // the clip has an arpeggiator of its own
                    {
                        const auto ab = juce::Rectangle<float>(bar.getRight() - 30.0f - soloRoom, bar.getY() + 1.5f, 27.0f, 10.0f);
                        g.setColour(accent);
                        g.fillRoundedRectangle(ab, 2.0f);
                        g.setColour(bg);
                        g.setFont(juce::Font(juce::FontOptions(Palette::fs(8.5f), juce::Font::bold)));
                        g.drawText("ARP", ab.toNearestInt(), juce::Justification::centred);
                        g.setColour(text.withAlpha(style.titleText));
                        g.setFont(juce::Font(juce::FontOptions(Palette::fs(10.5f), juce::Font::bold)));
                        nameRight = ab.getX();
                    }
                    if (clipOverrides(clip) && bar.getWidth() > 60.0f && nameRight - 32.0f > tx)   // the clip has sound settings of its own (side panel)
                    {
                        const auto sb2 = juce::Rectangle<float>(nameRight - 31.0f, bar.getY() + 1.5f, 28.0f, 10.0f);
                        g.setColour(accent);
                        g.drawRoundedRectangle(sb2, 2.0f, 1.0f);
                        g.setFont(juce::Font(juce::FontOptions(Palette::fs(8.5f), juce::Font::bold)));
                        g.drawText("SND", sb2.toNearestInt(), juce::Justification::centred);
                        g.setColour(text.withAlpha(style.titleText));
                        g.setFont(juce::Font(juce::FontOptions(Palette::fs(10.5f), juce::Font::bold)));
                        nameRight = sb2.getX();
                    }
                    if (tx < nameRight - 20.0f)
                        g.drawText((!clip.name.empty() ? juce::String(clip.name) : laneCount(t) > 1 ? "Take " + juce::String(lane + 1) : "Clip " + juce::String(i + 1)),
                                   (int) tx, (int) bar.getY(), juce::jmax(40, (int) (nameRight - tx - 6.0f)), 13, juce::Justification::centredLeft);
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

                if (isCollapsed(t))   // the notes as small marks: a folded clip with notes does not look empty
                    forEachClipNote(clip, [&](double ns, double nlen, const Note& note)
                    {
                        const float y = r.getBottom() - 7.0f - (r.getHeight() - 12.0f) * juce::jlimit(0.0f, 1.0f, ((float) note.pitch - base) / span);
                        g.setColour(Palette::pitchColour(note.pitch).withAlpha(style.notes));
                        g.fillRoundedRectangle(beatToX(ns), y, juce::jmax(2.0f, wpx(ns, nlen)), 3.0f, 1.5f);
                    });

                // Does this clip actually sound? Highlighted clips play alone; otherwise a highlighted track does (except while recording).
                const bool clipPlays = clipSounds(t, i);
                if (!isCollapsed(t))
                forEachClipNote(clip, [&](double ns, double nlen, const Note& note)
                {
                    const float level = playing && clipPlays && !song.tracks[(size_t) t].mute && !(noteLooping && !note.looped) ? noteLevel(t, i, note.pitch, ns, nlen, heard) : 0.0f;
                    const float ny = noteY(note.pitch, t, lane);
                    const float thick = 3.0f + level + 3.0f * note.velocity;   // louder = chunkier sprinkle
                    const float w = juce::jmax(3.0f, wpx(ns, nlen));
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
                    // A note that plays right now is just a little lighter, no glow.
                    g.setColour(Palette::pitchColour(note.pitch).withAlpha(style.notes)
                                    .interpolatedWith(Palette::pitchColour(note.pitch).interpolatedWith(Palette::soundingNote, 0.55f), level));
                    g.fillRoundedRectangle(nx, nyTop, w, thick, rad);
                });
            }
        }

        // Volume automation lines (a line from the first to the last point, flat outside them).
        // With several lanes every lane has its own line; the track line (if there is one) stays visible, fainter.
        for (int t = 0; t < n; ++t)
        {
            if (autoMode[t] == 0 || isCollapsed(t))
                continue;   // the volume button decides: hidden / shown / editable
            const auto col = Palette::trackColour(effectiveColour(song.tracks[(size_t) t])).brighter(0.3f);
            const float xl = (float) headerW, xr = (float) w;
            auto drawLine = [&](int lane, bool editable, float alpha)
            {
                const auto& pts = autoPts(t, lane);
                juce::Path line;
                if (pts.empty())
                {
                    line.startNewSubPath(xl, autoY(t, lane, 1.0f));
                    line.lineTo(xr, autoY(t, lane, 1.0f));
                }
                else
                {
                    line.startNewSubPath(xl, autoY(t, lane, pts.front().value));
                    for (auto& p : pts)
                        line.lineTo(beatToX(p.beat), autoY(t, lane, p.value));
                    line.lineTo(xr, autoY(t, lane, pts.back().value));
                }
                g.setColour(col.withAlpha(editable ? 0.95f : alpha));
                g.strokePath(line, juce::PathStrokeType(editable ? 2.0f : 1.6f));
                if (editable)
                    for (auto& p : pts)
                    {
                        g.setColour(col);
                        g.fillEllipse(beatToX(p.beat) - 4.5f, autoY(t, lane, p.value) - 4.5f, 9.0f, 9.0f);
                        g.setColour(bg);
                        g.drawEllipse(beatToX(p.beat) - 4.5f, autoY(t, lane, p.value) - 4.5f, 9.0f, 9.0f, 1.0f);
                    }
            };
            if (perLane(t))
            {
                if (!song.tracks[(size_t) t].volumeAuto.empty())
                    drawLine(-1, false, 0.3f);
                for (int l = 0; l < laneCount(t); ++l)
                    drawLine(l, autoEdit(t), 0.6f);
            }
            else
                drawLine(-1, autoEdit(t), 0.6f);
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
                                           beatToX(trimEnd) - beatToX(trimStart), (float) clipRowH(dragTrack, dl) - 3.0f);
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
                    const int gt = juce::jlimit(0, n - 1, sel.first + groupDTrack), gl = gc.lane + groupDLane;
                    const juce::Rectangle<float> gr(beatToX(gc.start + groupDelta), (float) clipTop(gt, gl),
                                                    wpx(gc.start + groupDelta, gc.length), (float) clipRowH(gt, gl) - 3.0f);
                    g.setColour(text.withAlpha(0.15f));
                    g.fillRoundedRectangle(gr, 4.0f);
                    g.setColour(text);
                    g.drawRoundedRectangle(gr, 4.0f, 1.5f);
                }

        // Collapsed time ranges are squeezed into one narrow column: it hides what would be squeezed in the other tracks.
        for (const auto& r : squeezed)
        {
            const float x0 = beatToX(r.s), x1 = beatToX(r.e);
            g.setColour(bg.withAlpha(0.94f));
            g.fillRect(x0, (float) rulerH, x1 - x0, (float) (bottom - rulerH));
        }

        // Sections: a border around the area and the name in a small tab.
        for (const auto& sc : song.sections)
        {
            if (numTracks() == 0)
                break;
            const auto r = sectionRect(sc);
            if (sc.collapsed)
            {
                g.setColour(laneBg.darker(0.3f));
                g.fillRoundedRectangle(r.reduced(1.0f), 5.0f);
                g.setColour(accent.withAlpha(0.28f));
                g.fillRoundedRectangle(r.reduced(1.0f), 5.0f);
                g.setColour(text.withAlpha(0.9f));
                g.setFont(juce::Font(juce::FontOptions(Palette::fs(20.0f), juce::Font::bold)));
                g.drawText(juce::String(sc.name), r.toNearestInt(), juce::Justification::centred);
            }
            g.setColour(accent.withAlpha(0.85f));
            g.drawRoundedRectangle(r.reduced(1.0f), 5.0f, 2.0f);
            const auto lr = sectionLabelRect(sc).toFloat();
            g.setColour(accent);
            g.fillRoundedRectangle(lr, 4.0f);
            g.setColour(bg);
            juce::Path tri;   // v = open, > = collapsed
            const float tx = lr.getX() + 4.0f, ty = lr.getCentreY();
            if (sc.collapsed)
                tri.addTriangle(tx, ty - 3.5f, tx, ty + 3.5f, tx + 5.0f, ty);
            else
                tri.addTriangle(tx - 0.5f, ty - 2.5f, tx + 6.0f, ty - 2.5f, tx + 2.75f, ty + 3.0f);
            g.fillPath(tri);
            g.setFont(juce::Font(juce::FontOptions(Palette::fs(11.5f), juce::Font::bold)));
            g.drawText(juce::String(sc.name), lr.withTrimmedLeft(12.0f).toNearestInt(), juce::Justification::centred);
        }

        if (secDrag >= 0 && secDrag < (int) song.sections.size() && secDragDelta != 0.0)
        {
            auto gr = sectionRect(song.sections[(size_t) secDrag]);
            gr.setX(secGhostX);
            g.setColour(accent.withAlpha(0.18f));
            g.fillRoundedRectangle(gr, 5.0f);
            g.setColour(accent);
            g.drawRoundedRectangle(gr, 5.0f, 2.0f);
        }

        // Selection rectangle.
        if (marquee)
        {
            g.setColour(accent.withAlpha(0.14f));
            g.fillRect(marqueeRect);
            g.setColour(accent.withAlpha(0.9f));
            g.drawRect(marqueeRect, 1);
        }

        // Clip being dragged: outline where it will land.
        if (dragMoving && dragTrack < n && dragClip < (int) song.tracks[(size_t) dragTrack].clips.size())
        {
            const auto& clip = song.tracks[(size_t) dragTrack].clips[(size_t) dragClip];
            const int gl = juce::jlimit(0, laneCount(ghostTrack) - 1, ghostLane);
            const juce::Rectangle<float> r(beatToX(ghostStart), (float) clipTop(ghostTrack, gl),
                                           wpx(ghostStart, clip.length), (float) clipRowH(ghostTrack, gl) - 3.0f);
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
                           juce::jmax(2.0f, wpx(note.start, note.length)), ll > 0 ? 3.0f : 4.0f);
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
                        const float w = juce::jmax(6.0f, wpx(heldStartBeat[p], beats));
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

    // The first lane of a track is soloed with the track's own S (a soloed first lane shows a small S at its left edge);
    // the lanes below have an S button in their header.
    for (int t = 0; t < n && t < maxTracks; ++t)
        for (int l = 0; l < 1 && l < laneCount(t); ++l)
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
    if (vividClips)
        for (int t = 0; t < n; ++t)
        {
            g.setColour(Palette::flatLanes ? laneBg : laneBg.darker(0.35f));   // the same base and tint as the lane next to it
            g.fillRect(0, laneTop(t), headerW, blockH(t));
            g.setColour(laneTint(Palette::trackColour(effectiveColour(song.tracks[(size_t) t])), lit(t) ? 0.124f : 0.11f));
            g.fillRect(0, laneTop(t), headerW, blockH(t));
            g.setColour(Palette::trackColour(effectiveColour(song.tracks[(size_t) t])).withAlpha(0.9f));
            g.fillRect(0, laneTop(t), 2, blockH(t));   // colour stripe at the left edge
        }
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
            if (!vividClips)   // (with track colours the header keeps its own colour; the stronger tint already marks it)
            {
                g.setColour(Palette::headerArmed);   // active header: a little lighter, still purple
                g.fillRect(0, top, headerW - 1, blockH(t));
            }
            g.setColour(sequencer.isRecording() && t == armedTrack ? rec : Palette::armedMark);
            g.fillRect(0, top, vividClips ? 2 : 5, blockH(t));   // arm marker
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
                auto nameArea = nameRect(t);
                if (hasLoopChip(t))
                    nameArea.setRight(loopChipRect(t).getX() - 3);
                if (tr.instrument == Instrument::drums)   // a drum before the name: seen at once which track is the beat
                    DrumIcons::draw(g, 0, nameArea.removeFromLeft(drumIconW).withTrimmedRight(3).toFloat(), Palette::trackColour(effectiveColour(tr)));
                g.drawText(juce::String(tr.name), nameArea, juce::Justification::left);
                if (trackPlays(t))
                {
                    const auto nr = nameRect(t);
                    const float tw = juce::Font(juce::FontOptions(Palette::fs(13.0f))).getStringWidthFloat(juce::String(tr.name));
                    drawPlayingBars(t, juce::jmin((float) nr.getRight() - 14.0f, (float) nr.getX() + (tr.instrument == Instrument::drums ? (float) drumIconW : 0.0f) + tw + 8.0f), (float) nr.getBottom() - 4.0f,
                                    Palette::trackColour(effectiveColour(tr)));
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
            bool clipArp = false;   // some clip of the track has ARP: the button is half filled
            for (const auto& c : tr.clips)
                clipArp = clipArp || (c.over.ownArp && c.over.arp.on);
            g.setColour(aon ? accent : Palette::control);
            g.fillRoundedRectangle(pr, 3.0f);
            if (!aon && clipArp)
            {
                g.setColour(accent.withAlpha(0.5f));
                g.fillRoundedRectangle(pr, 3.0f);
            }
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
            const bool on = autoEdit(t), shown = autoMode[t] == 1, has = !tr.volumeAuto.empty() || !tr.laneAuto.empty();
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
            auto nameArea = nameRect(t);
            if (hasLoopChip(t) && loopLane < 1)
                nameArea.setRight(loopChipRect(t).getX() - 3);
            if (tr.instrument == Instrument::drums)   // a drum before the name: seen at once which track is the beat
                DrumIcons::draw(g, 0, nameArea.removeFromLeft(drumIconW).withTrimmedRight(3).toFloat(), Palette::trackColour(effectiveColour(tr)));
            g.drawText(juce::String(tr.name), nameArea, juce::Justification::left);
        }
        if (trackPlays(t))
        {
            const auto nr = nameRect(t);
            const float tw = juce::Font(juce::FontOptions(Palette::fs(14.0f))).getStringWidthFloat(juce::String(tr.name));
            drawPlayingBars(t, juce::jmin((float) nr.getRight() - 14.0f, (float) nr.getX() + (tr.instrument == Instrument::drums ? (float) drumIconW : 0.0f) + tw + 8.0f), (float) nr.getBottom() - 4.0f,
                            Palette::trackColour(effectiveColour(tr)));
        }

        if (laneHeight(t) >= 56)
        {
            g.setColour(Palette::trackColour(effectiveColour(song.tracks[(size_t) t])).withAlpha(0.9f));
            g.setFont(Palette::fs(11.5f));
            g.drawText(tr.instrument == Instrument::vst ? juce::String(tr.vstName) : juce::String(instrumentLabel(tr.instrument)),
                       instrumentRect(t), juce::Justification::left);
        }

        if (laneHeight(t) >= 56)
        {
            const auto sr = soundRect(t).toFloat();
            const SoundPatch none;
            const auto& sp = tr.patch;
            const bool changed = tr.env.custom || ! tr.effects.empty() || sp.detune != none.detune || sp.glide != none.glide || sp.lfoAmt != none.lfoAmt || sp.osc2Level != none.osc2Level;
            g.setColour(changed ? accent : track);   // lit when the track has a sound of its own
            g.fillRoundedRectangle(sr, 3.0f);
            g.setColour(changed ? bg : dim);
            g.setFont(Palette::fs(10.5f));
            g.drawText("Sound", sr, juce::Justification::centred);

        }

        drawSolo(t);
        const auto m = muteRect(t);
        g.setColour(tr.mute ? muted : track);
        g.fillRoundedRectangle(m.toFloat(), 3.0f);
        g.setColour(tr.mute ? bg : dim);
        g.setFont(Palette::fs(12.0f));
        g.drawText("M", m, juce::Justification::centred);

        // Own sound settings of the take lanes below the first: a name and four small buttons per lane.
        if (laneHeight(t) >= 56)
            for (int l = 1; l < laneCount(t); ++l)
            {
                const auto& ls = laneSettingsOf(tr, l);
                g.setColour(tr.mute || ls.muted ? dim : text);   // like the track's name
                g.setFont(Palette::fs(11.0f));
                g.drawText("Lane " + juce::String(l + 1), 22, clipTop(t, l) + headerRow(t, 4, 8), headerW - 50, 16, juce::Justification::left);
                {
                    const bool so = l < 32 && ((soloedLanes[t] >> l) & 1u) != 0;
                    const auto sr = laneSoloRect(t, l).toFloat();
                    g.setColour(so ? accent : track);
                    g.fillRoundedRectangle(sr, 3.0f);
                    g.setColour(so ? bg : dim);
                    g.setFont(Palette::fs(12.0f));
                    g.drawText("S", sr, juce::Justification::centred);
                    const bool mu = ls.muted;
                    const auto mr = laneMuteRect(t, l).toFloat();
                    g.setColour(mu ? muted : track);
                    g.fillRoundedRectangle(mr, 3.0f);
                    g.setColour(mu ? bg : dim);
                    g.drawText("M", mr, juce::Justification::centred);
                }
                static const char* names[3] = { "Pan", "ARP", "Sound" };
                const bool on[3] = { ls.ownPan, ls.ownArp && ls.arp.on, ls.ownSound || ls.ownFx };
                for (int k = 0; k < 3; ++k)
                {
                    const auto br = laneBtnRect(t, l, k).toFloat();
                    g.setColour(on[k] ? accent : track);
                    g.fillRoundedRectangle(br, 3.0f);
                    if (k == 1 && !on[k])
                    {
                        bool clipArp = false;   // a clip of this lane has ARP: half filled
                        for (const auto& c : tr.clips)
                            clipArp = clipArp || (c.over.ownArp && c.over.arp.on && c.lane == l);
                        if (clipArp)
                        {
                            g.setColour(accent.withAlpha(0.5f));
                            g.fillRoundedRectangle(br, 3.0f);
                        }
                    }
                    g.setColour(on[k] ? bg : dim);
                    g.setFont(Palette::fs(10.5f));
                    g.drawText(names[k], br, juce::Justification::centred);
                }
            }

        // the faders: a wedge that grows to the right, filled up to the level (the track's, and one per lane below the first)
        auto drawFader = [&](juce::Rectangle<int> area, float volume, bool silent, bool held, float playing)
        {
            const auto v = area.toFloat();
            const float level = juce::jlimit(0.0f, maxVolume, volume);
            const float x = v.getX() + gainToFader(level) * v.getWidth();
            const float cy = v.getCentreY();
            const auto colour = Palette::trackColour(effectiveColour(tr)).withMultipliedSaturation(silent ? 0.25f : 1.0f)
                                    .withAlpha(silent ? 0.45f : 1.0f);

            juce::Path wedge;
            wedge.addTriangle(v.getX(), cy + 5.0f, v.getRight(), cy + 5.0f, v.getRight(), cy - 5.0f);
            g.setColour(dim.withAlpha(0.25f));
            g.fillPath(wedge);
            {
                juce::Graphics::ScopedSaveState state(g);
                g.reduceClipRegion(juce::Rectangle<float>(v.getX(), cy - 6.0f, x - v.getX(), 12.0f).getSmallestIntegerContainer());
                g.setColour(colour.withMultipliedAlpha(0.45f));
                g.fillPath(wedge);
            }
            if (playing > 0.001f)   // what is being played right now lights up inside the wedge
            {
                juce::Graphics::ScopedSaveState state(g);
                g.reduceClipRegion(juce::Rectangle<float>(v.getX(), cy - 6.0f, v.getWidth() * std::sqrt(juce::jmin(1.0f, playing)), 12.0f).getSmallestIntegerContainer());   // root: quiet sounds show too (the wedge is flat on the left)
                // the colour turns gradually too: to amber when loud, to red close to the top
                g.setColour(colour.brighter(0.25f).interpolatedWith(muted, juce::jlimit(0.0f, 1.0f, (playing - 0.62f) / 0.16f))
                                .interpolatedWith(rec, juce::jlimit(0.0f, 1.0f, (playing - 0.90f) / 0.08f)));
                g.fillPath(wedge);
            }
            g.setColour(dim.withAlpha(0.7f));   // 0 dB: to the right of it the fader boosts
            g.fillRect(v.getX() + unityFader * v.getWidth(), cy - 2.0f, 1.0f, 7.0f);
            if (held)
            {
                const juce::Rectangle<float> label(juce::jlimit(v.getX(), v.getRight() - 54.0f, x - 27.0f), v.getY() - 17.0f, 54.0f, 16.0f);
                g.setColour(bg);
                g.fillRoundedRectangle(label, 3.0f);
                g.setColour(text);
                g.setFont(Palette::fs(10.5f));
                g.drawText(level < 0.001f ? juce::String("-inf dB") : (level > 1.005f ? "+" : "") + juce::String(20.0f * std::log10(level), 1) + " dB",
                           label, juce::Justification::centred);
            }
        };
        drawFader(volumeRect(t), tr.volume, tr.mute, volumeDragTrack == t && volumeDragLane < 1,
                  t < maxTracks ? sliderLevels[t] : 0.0f);
        for (int l = 1; l < laneCount(t); ++l)
            drawFader(laneVolumeRect(t, l), laneSettingsOf(tr, l).volume, tr.mute || laneSettingsOf(tr, l).muted,
                      volumeDragTrack == t && volumeDragLane == l, 0.0f);


    }
    if (loopTrack >= 0 && loopTrack < n && hasLoopChip(loopTrack))
    {
        const auto chip = loopChipRect(loopTrack).toFloat();
        g.setColour(accent);
        g.fillRoundedRectangle(chip, 2.5f);
        g.setColour(bg);
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(9.0f), juce::Font::bold)));
        g.drawText(loopLane == 0 && ! isCollapsed(loopTrack) ? "LOOP L1" : "LOOP", chip.toNearestInt(), juce::Justification::centred);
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
            g.fillRect(0, laneTop(t), w, 2);                 // top, bottom and left only: the track goes on to the right
            g.fillRect(0, laneTop(t) + blockH(t) - 2, w, 2);
            g.fillRect(0, laneTop(t) + 2, 2, blockH(t) - 4);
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
        if (loopFrom >= 0.0 || loopTo >= 0.0)   // the loop range: a bar along the bottom of the ruler
        {
            const double a = loopFrom >= 0.0 ? loopFrom : loopTo - 1.0, b = loopTo >= 0.0 ? loopTo : loopFrom + 1.0;
            const float x0 = beatToX(a), x1 = beatToX(b);
            const bool both = loopFrom >= 0.0 && loopTo >= 0.0;
            g.setColour(accent.withAlpha(both ? 0.22f : 0.12f));
            g.fillRect(x0, 0.0f, x1 - x0, (float) rulerH);
            g.setColour(accent);
            if (both)
                g.fillRect(x0, (float) rulerH - 4.0f, x1 - x0, 4.0f);
            if (loopFrom >= 0.0)
                g.fillRect(x0, 0.0f, 2.0f, (float) rulerH);
            if (loopTo >= 0.0)
                g.fillRect(x1 - 2.0f, 0.0f, 2.0f, (float) rulerH);
        }
        const auto first = (juce::int64) std::floor(unwarp(viewStart));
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
            bool hidden = false;   // inside a collapsed block: no numbers, they would pile up at its edge
            for (const auto& r : squeezed)
                hidden = hidden || ((double) k * barLen >= r.s - 1.0e-9 && (double) k * barLen < r.e - 1.0e-9);
            if (hidden)
                continue;
            // Top row: the bar number. Bottom row: the beats of the bar, while there is room for them.
            if (ppb >= 13.0 || k % labelStep == 0)
            {
                g.setColour(dim);
                g.setFont(Palette::fs(12.0f));
                g.drawText(juce::String(k + 1), (int) x + 4, 3, 40, 17, juce::Justification::left);
            }
            if (ppb >= 13.0)
            {
                g.setColour(dim.withAlpha(0.65f));
                g.setFont(Palette::fs(10.0f));
                for (int j = 0; (double) j < barLen - 1.0e-9; ++j)
                {
                    const float bx = beatToX((double) k * barLen + j);
                    if (j > 0)
                        g.fillRect(bx, (float) rulerH - 16.0f, 1.0f, 15.0f);
                    g.drawText(juce::String(j + 1), (int) bx + 4, 21, 20, 15, juce::Justification::left);
                }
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
    // Squeezed (collapsed) time ranges: one block in the ruler with the names of the sections in it.
    for (const auto& r : squeezed)
    {
        const float x0 = beatToX(r.s), x1 = beatToX(r.e);
        g.setColour(bg);
        g.fillRect(x0, 0.0f, x1 - x0, (float) rulerH);
        g.setColour(accent.withAlpha(0.3f));
        g.fillRect(x0, 0.0f, x1 - x0, (float) rulerH);
        juce::String names;
        for (const auto& sc : song.sections)
            if (sc.collapsed && sc.start < r.e - 1.0e-9 && sc.end > r.s + 1.0e-9)
                names << (names.isEmpty() ? "" : " + ") << juce::String(sc.name);
        g.setColour(text);
        g.setFont(juce::Font(juce::FontOptions(Palette::fs(13.0f), juce::Font::bold)));
        g.drawText(names, juce::Rectangle<float>(x0, 0.0f, x1 - x0, (float) rulerH).toNearestInt(), juce::Justification::centred);
    }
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
    const auto v = volumeDragLane < 1 ? volumeRect(t) : laneVolumeRect(t, volumeDragLane);
    float position = juce::jlimit(0.0f, 1.0f, (float) (x - v.getX()) / (float) v.getWidth());
    if (std::abs(position - unityFader) < 0.015f)
        position = unityFader;   // easy to hit 0 dB
    const float value = faderToGain(position);
    if (volumeDragLane < 1 && onSetVolume)
        onSetVolume(t, value);
    else if (volumeDragLane >= 1 && onSetLaneVolume)
        onSetLaneVolume(t, volumeDragLane, value);
    repaint();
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
    headBeatHeld = juce::jmax(0.0, free ? beat : std::round(beat / grid) * grid);
    if (onSeek)
        onSeek(headBeatHeld);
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
        if (!inRow(t, clips[(size_t) i].lane, lane))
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
    if (onHeaderEdge(e.x, e.y))
    {
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        return;
    }
    int t = 0, c = 0;
    const bool resize = nearPlayhead(e.x, e.y) || (e.y >= rulerH && edgeAt(e.x, e.y, t, c) != 0);
    setMouseCursor(resize ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

juce::Rectangle<int> TimelineComponent::markerRect(int i, double beat) const
{
    const float tw = juce::Font(juce::FontOptions(Palette::fs(12.0f))).boldened().getStringWidthFloat(juce::String::fromUTF8(song.markers[(size_t) i].name.c_str()));
    return { (int) beatToX(beat), 3, juce::jlimit(22, 180, (int) tw + 12), 17 };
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
    if (e.x >= headerW)
        headerPicked = false;
    refreshSqueezed();
    if (!e.mods.isMiddleButtonDown() && !e.mods.isPopupMenu() && onHeaderEdge(e.x, e.y))
    {
        headerDrag = true;   // drag the right edge of the track header: its width
        headerDownW = headerW;
        return;
    }
    if (renamingTrack >= 0 || renamingClip >= 0)
        commitRename();

    if (e.mods.isMiddleButtonDown())
    {
        // Middle mouse button: grab the timeline and move it around (sideways and up / down).
        panning = true;
        middleClipT = middleClipI = -1;
        if (e.y >= rulerH && e.x >= headerW)
        {
            const int mt = trackAt(e.y);
            if (mt >= 0 && mt < numTracks())
            {
                const auto& cl = song.tracks[(size_t) mt].clips;
                const int lane = laneAtY(mt, e.y);
                const double beat = xToBeat((float) e.x);
                for (int i = (int) cl.size(); --i >= 0;)
                    if (inRow(mt, cl[(size_t) i].lane, lane) && beat >= cl[(size_t) i].start && beat < cl[(size_t) i].start + cl[(size_t) i].length)
                    {
                        middleClipT = mt;
                        middleClipI = i;
                        break;
                    }
            }
        }
        panViewStart = viewStart;
        panScrollY = scrollY;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }

    // A section's name tab: click highlights all its clips, right-click offers rename / delete.
    if (e.x >= headerW && e.y >= rulerH && numTracks() > 0)
        for (int k = (int) song.sections.size(); --k >= 0;)
            if (sectionLabelRect(song.sections[(size_t) k]).contains(e.getPosition())
                || (song.sections[(size_t) k].collapsed && sectionRect(song.sections[(size_t) k]).contains(e.getPosition().toFloat())))
            {
                if (e.mods.isPopupMenu())
                {
                    juce::PopupMenu menu;
                    menu.addItem(6, "Loop section", !SongEdit::clipsInSection(song, song.sections[(size_t) k]).empty());
                    menu.addItem(3, song.sections[(size_t) k].collapsed ? "Expand section" : "Collapse section");
                    menu.addItem(1, "Rename section...");
                    menu.addItem(4, "Duplicate section");
                    menu.addItem(5, "Select its clips");
                    menu.addItem(2, "Delete section (the clips stay)");
                    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea({ e.getScreenX(), e.getScreenY(), 1, 1 }),
                        [this, k](int r)
                        {
                            if (r == 6 && onLoopSection) onLoopSection(k);
                            if (r == 1 && onRenameSection) onRenameSection(k);
                            if (r == 2 && onDeleteSection) onDeleteSection(k);
                            if (r == 3 && onToggleSection) onToggleSection(k);
                            if (r == 4 && onDuplicateSection) onDuplicateSection(k);
                            if (r == 5 && k < (int) song.sections.size()) highlight(SongEdit::clipsInSection(song, song.sections[(size_t) k]));
                        });
                }
                else if (sectionLabelRect(song.sections[(size_t) k]).contains(e.getPosition())
                         && e.x < sectionLabelRect(song.sections[(size_t) k]).getX() + 14)
                {
                    if (onToggleSection) onToggleSection(k);   // the little triangle
                }
                else
                {
                    const auto sel = SongEdit::clipsInSection(song, song.sections[(size_t) k]);
                    secDrag = k;   // dragging the tab (or a collapsed block) moves the whole section
                    secDragDelta = 0.0;
                    secDownBeat = e.x - sectionRect(song.sections[(size_t) k]).getX();   // (the grab point inside the section, in pixels)
                    extraSel.clear();
                    selectedClip = -1;
                    if (!sel.empty())
                    {
                        selectedClipTrack = sel.front().first;
                        selectedClip = sel.front().second;
                        extraSel.assign(sel.begin() + 1, sel.end());
                        if (onSelect) onSelect(selectedClipTrack, selectedClip);
                    }
                    repaint();
                }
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
            const int bar = juce::jmax(0, (int) std::floor(beat / song.barBeats() + 1.0e-9));
            menu.addItem(7, "Loop starts here");
            menu.addItem(8, "Loop ends here");
            menu.addItem(9, "Clear loop range", loopFrom >= 0.0 || loopTo >= 0.0);
            menu.addSeparator();
            menu.addItem(1, "Add section marker here");
            menu.addSeparator();
            const int beatInBar = juce::jmax(0, (int) std::floor(beat - bar * song.barBeats() + 1.0e-9));
            menu.addItem(3, "Select everything from here on");
            menu.addItem(2, "Remove bar " + juce::String(bar + 1) + " (later bars move left)");
            menu.addItem(4, "Remove beat " + juce::String(bar + 1) + "." + juce::String(beatInBar + 1));
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea({ e.getScreenX(), e.getScreenY(), 1, 1 }),
                [this, beat, bar](int r)
                {
                    if (r == 1 && onAddMarker) onAddMarker(beat);
                    else if (r >= 7 && r <= 9 && onLoopMark) onLoopMark(std::floor(beat + 1.0e-9), r - 7);
                    else if (r == 2 && onRemoveBar) onRemoveBar(bar);
                    else if (r == 3) highlightFrom(std::round(beat / grid()) * grid());
                    else if (r == 4 && onRemoveBeat) onRemoveBeat(std::floor(beat + 1.0e-9));
                });
            return;
        }
    }

    if (e.x >= headerW && t >= 0 && t < numTracks() && autoEdit(t) && !isCollapsed(t) && e.y >= rulerH)   // editing the volume line
    {
        const int lane = autoLaneAt(t, e.y);   // -1: the whole track has one line
        auto pts = autoPts(t, lane);
        int hit = -1;
        for (int i = 0; i < (int) pts.size(); ++i)
            if (std::abs(beatToX(pts[(size_t) i].beat) - (float) e.x) <= 8.0f && std::abs(autoY(t, lane, pts[(size_t) i].value) - (float) e.y) <= 8.0f)
                hit = i;
        if (hit >= 0 && (e.mods.isPopupMenu() || e.mods.isShiftDown()))
        {
            pts.erase(pts.begin() + hit);   // right-click or shift-click removes a point
            if (onSetAutomation) onSetAutomation(t, lane, pts);
            return;
        }
        if (hit < 0 && e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem(1, "Clear volume line", !pts.empty());
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea({ e.getScreenX(), e.getScreenY(), 1, 1 }),
                [this, t, lane](int r) { if (r == 1 && onSetAutomation && t < numTracks()) onSetAutomation(t, lane, {}); });
            return;
        }
        if (hit < 0 && !e.mods.isPopupMenu())
        {
            AutoPoint p;
            p.beat = juce::jmax(0.0, xToBeat((float) e.x));
            if (!e.mods.isCtrlDown())
                p.beat = std::round(p.beat / grid()) * grid();
            p.value = autoValueAt(t, lane, (float) e.y);
            hit = 0;
            while (hit < (int) pts.size() && pts[(size_t) hit].beat < p.beat) ++hit;
            pts.insert(pts.begin() + hit, p);
            if (onSetAutomation) onSetAutomation(t, lane, pts);
        }
        if (hit >= 0)
        {
            autoDragTrack = t;
            autoDragLane = lane;
            autoDragIdx = hit;
        }
        return;
    }

    if (e.x < headerW)
    {
        if (false && t < 0 && masterRect().expanded(2, 6).contains(e.getPosition()))   // (the master slider is gone from the timeline; the Mixer has it)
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
        if (t >= 0 && t < numTracks() && !isCollapsed(t) && !e.mods.isPopupMenu() && laneHeight(t) >= 56 && e.y >= rulerH)
        {
            const int l = laneAtY(t, e.y);
            if (l >= 1 && laneMuteRect(t, l).expanded(1).contains(e.getPosition()))
            {
                if (onSetLaneMute)
                    onSetLaneMute(t, l, !laneSettingsOf(song.tracks[(size_t) t], l).muted);
                return;
            }
            if (l >= 1 && l < 32 && laneSoloRect(t, l).expanded(1).contains(e.getPosition()))
            {
                if (onSetLaneSolo)
                    onSetLaneSolo(t, l, ((soloedLanes[t] >> l) & 1u) == 0);   // solo this lane (like a track's S)
                return;
            }
            if (l >= 1)
                for (int k = 0; k < 3; ++k)
                    if (laneBtnRect(t, l, k).expanded(1).contains(e.getPosition()))
                    {
                        if (onLaneSetting)
                            onLaneSetting(t, l, k == 0 ? 2 : k == 1 ? 5 : 6);   // pan, arpeggiator, sound of that lane
                        return;
                    }
        }
        if (t < 0 || t >= numTracks())
        {
            return;   // empty space below the tracks: the selection stays
        }

        if (!e.mods.isPopupMenu() && hasLoopChip(t) && loopChipRect(t).expanded(2).contains(e.getPosition()))
        {
            if (onLoopScope)
                onLoopScope(t, loopLane);   // the chip switches it off
            return;
        }

        if (!e.mods.isPopupMenu() && collapseRect(t).expanded(3).contains(e.getPosition()))
        {
            if (onSetCollapsed)
                onSetCollapsed(t, !isCollapsed(t));   // fold / unfold
            return;
        }

        if (!isCollapsed(t) && !e.mods.isPopupMenu() && laneHeight(t) >= 56 && soundRect(t).contains(e.getPosition()))
        {
            if (onOpenSound)
                onOpenSound(t);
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
            menu.addItem(2, "Clear all lane lines", !song.tracks[(size_t) t].laneAuto.empty());
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea({ e.getScreenX(), e.getScreenY(), 1, 1 }),
                [this, t](int r)
                {
                    if (onSetAutomation && t < numTracks() && r == 1) onSetAutomation(t, -1, {});
                    if (onSetAutomation && t < numTracks() && r == 2) onSetAutomation(t, -2, {});
                });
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
            const int menuLane = isCollapsed(t) || laneCount(t) < 2 ? -1 : laneAtY(t, e.y);
            menu.addItem(5, "Loop track", ! song.tracks[(size_t) t].clips.empty(), loopTrack == t && loopLane < 0);
            if (menuLane >= 0)
                menu.addItem(6, "Loop lane " + juce::String(menuLane + 1),
                             ! SongEdit::clipsOfLane(song, t, menuLane).empty(), loopTrack == t && loopLane == menuLane);
            menu.addSeparator();
            menu.addItem(2, "Change instrument...");
            menu.addItem(10, "Copy sound (instrument and settings)");
            menu.addItem(11, "Paste sound", canPasteSound);
            menu.addItem(12, "Save as favourite...");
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
                // Sound settings of one take lane: whatever is not changed follows the track.
                juce::PopupMenu lanesMenu;
                for (int l = 0; l < laneCountOf(tr) && l < 16; ++l)
                {
                    const auto& ls = laneSettingsOf(tr, l);
                    juce::PopupMenu m;
                    m.addItem(600 + l * 10 + 0, "Tone / decay...", true, ls.ownSound);
                    m.addItem(600 + l * 10 + 1, "Envelope...", true, ls.ownSound && ls.env.custom);
                    m.addItem(600 + l * 10 + 2, "Pan...", true, ls.ownPan);
                    m.addItem(600 + l * 10 + 3, "Effects...", tr.instrument != Instrument::vst, ls.ownFx);
                    m.addItem(600 + l * 10 + 5, "Arpeggiator...", true, ls.ownArp);
                    m.addSeparator();
                    m.addItem(600 + l * 10 + 4, "Follow the track again", ls.any());
                    m.addSeparator();
                    m.addItem(600 + l * 10 + 6, "Copy sound");
                    m.addItem(600 + l * 10 + 7, "Paste sound", canPasteSound);
                    lanesMenu.addSubMenu("Lane " + juce::String(l + 1) + (ls.any() ? "  (own settings)" : ""), m);
                }
                menu.addSubMenu("Lane sound...", lanesMenu, !isCollapsed(t));
            }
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
            menu.showMenuAsync(juce::PopupMenu::Options(), [this, t, tonic, isMinor, menuLane](int result)
            {
                if (result >= 500 && result < 520)
                {
                    if (onDeleteLane)
                        onDeleteLane(t, result - 500);
                    return;
                }
                if (result >= 600 && result < 760)
                {
                    const int lane = (result - 600) / 10, what = (result - 600) % 10;
                    if (what == 6)      { if (onCopySound) onCopySound(t, lane); }
                    else if (what == 7) { if (onPasteSound) onPasteSound(t, lane); }
                    else if (onLaneSetting)
                        onLaneSetting(t, lane, what);
                    return;
                }
                if (result >= 300 && result < 301 + Palette::numSwatches)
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
                if ((result == 5 || result == 6) && onLoopScope)   onLoopScope(t, result == 5 ? -1 : menuLane);
                else if (result == 1 && onDeleteTrack)         onDeleteTrack(t);
                else if (result == 2 && onPickInstrument) onPickInstrument(t);
                else if (result == 3)                     beginRename(t);
                else if (result == 10)                    { if (onCopySound) onCopySound(t, -1); }
                else if (result == 11)                    { if (onPasteSound) onPasteSound(t, -1); }
                else if (result == 12)                    { if (onSaveFavourite) onSaveFavourite(t); }
                else if (result == 4 && onAddLane)        onAddLane(t);
            });
            return;
        }

        if (!isCollapsed(t) && volumeRect(t).expanded(4, 3).contains(e.getPosition()))
        {
            volumeDragTrack = t;
            volumeDragLane = -1;
            setVolumeFromX(t, e.x);
            return;
        }
        if (!isCollapsed(t) && laneAtY(t, e.y) >= 1 && laneVolumeRect(t, laneAtY(t, e.y)).expanded(4, 3).contains(e.getPosition()))
        {
            volumeDragTrack = t;
            volumeDragLane = laneAtY(t, e.y);
            setVolumeFromX(t, e.x);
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
        else if (laneHeight(t) >= 56 && instrumentRect(t).contains(e.getPosition()))
        {
            if (onSelect) onSelect(t, -1);
            if (onClickInstrument) onClickInstrument(t);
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
        return;   // clicked outside of any track: the selection stays
    }

    // Shift+click: add a clip to the highlighted ones, or take it out again.
    if (e.mods.isShiftDown() && !e.mods.isPopupMenu() && t >= 0 && t < numTracks())
    {
        const auto& cl = song.tracks[(size_t) t].clips;
        const int lane = laneAtY(t, e.y);
        const double beat = xToBeat((float) e.x);
        for (int i = (int) cl.size(); --i >= 0;)
            if (inRow(t, cl[(size_t) i].lane, lane) && beat >= cl[(size_t) i].start && beat < cl[(size_t) i].start + cl[(size_t) i].length)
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
            if (inRow(t, clips[(size_t) i].lane, lane) && beat >= clips[(size_t) i].start && beat < clips[(size_t) i].start + clips[(size_t) i].length)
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
                        groupGrabTrack = t;
                        groupGrabLane = isCollapsed(t) ? clips[(size_t) i].lane : laneAtY(t, e.y);
                        groupDTrack = groupDLane = 0;
                        collapseTrack = t;
                        collapseClip = i;
                        dragClip = -1;   // the single-clip drag stays off
                    }
                }
                break;
            }
        toggleOnUp = selectedClip >= 0 && prevClip == selectedClip && prevClipTrack == t;
        if (selectedClip < 0 && e.mods.isPopupMenu() && onLaneMenu)
        {
            if (onSelect)
                onSelect(t, -1);
            onLaneMenu(t, laneAtY(t, e.y), beat);
            repaint();
            return;
        }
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

void TimelineComponent::highlight(const std::vector<std::pair<int, int>>& clips)
{
    extraSel.clear();
    selectedClip = -1;
    if (!clips.empty())
    {
        selectedClipTrack = clips.front().first;
        selectedClip = clips.front().second;
        extraSel.assign(clips.begin() + 1, clips.end());
        if (onSelect)
            onSelect(selectedClipTrack, selectedClip);
    }
    repaint();
}

void TimelineComponent::highlightFrom(double beat)
{
    std::vector<std::pair<int, int>> found;
    for (int t = 0; t < (int) song.tracks.size(); ++t)
        for (int i = 0; i < (int) song.tracks[(size_t) t].clips.size(); ++i)
            if (song.tracks[(size_t) t].clips[(size_t) i].start >= beat - 1.0e-9)
                found.emplace_back(t, i);
    highlight(found);
}

void TimelineComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    refreshSqueezed();
    // Double-click on a section's name renames it; on a collapsed section's block it expands it again.
    if (e.x >= headerW && e.y >= rulerH && numTracks() > 0)
        for (int k = (int) song.sections.size(); --k >= 0;)
        {
            const auto& sc = song.sections[(size_t) k];
            const auto lr = sectionLabelRect(sc);
            if (lr.contains(e.getPosition()))
            {
                if (e.x >= lr.getX() + 14 && onRenameSection) onRenameSection(k);
                return;
            }
            if (sc.collapsed && sectionRect(sc).contains(e.getPosition().toFloat()))
            {
                if (onToggleSection) onToggleSection(k);
                return;
            }
        }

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
        else if (!isCollapsed(t) && volumeRect(t).expanded(4, 3).contains(e.getPosition()) && onSetVolume)
        {
            onSetVolume(t, Track{}.volume);   // double-click the fader: back to the starting level
            volumeDragTrack = -1;
            repaint();
        }
        else if (!isCollapsed(t) && laneAtY(t, e.y) >= 1 && laneVolumeRect(t, laneAtY(t, e.y)).expanded(4, 3).contains(e.getPosition()) && onSetLaneVolume)
        {
            onSetLaneVolume(t, laneAtY(t, e.y), 1.0f);
            volumeDragTrack = -1;
            repaint();
        }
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
    refreshSqueezed();
    if (headerDrag)
    {
        setHeaderWidth(headerDownW + e.getDistanceFromDragStartX());
        return;
    }
    if (secDrag >= 0 && secDrag < (int) song.sections.size())
    {
        const double bar = song.barBeats();
        const auto& sc = song.sections[(size_t) secDrag];
        const double step = e.mods.isAltDown() ? bar : 1.0;   // whole beats; Alt: whole bars
        const float p = (float) e.x - (float) secDownBeat;   // where the section's left edge would be
        double target = xToBeat(p);
        if (sc.collapsed)
        {
            // The block stands for the whole section: left of it the time is as it is, right of it the block's own width does not count.
            const auto r = sectionRect(sc);
            if (p > r.getX())
                target = xToBeat(p + r.getWidth()) - (sc.end - sc.start);
        }
        secGhostX = p;
        double d = std::round((target - sc.start) / step) * step;
        secDragDelta = std::max(d, -sc.start);
        if (!sc.collapsed)
            secGhostX = beatToX(sc.start + secDragDelta);   // (the expanded outline snaps; the collapsed block follows the mouse)
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        repaint();
        return;
    }
    if (headerDownT >= 0)
    {
        if (downOnEmpty)
        {
            if (std::abs(e.y - headerDownY) > 6 || e.getDistanceFromDragStartX() > 6 || e.getDistanceFromDragStartX() < -6)
            {
                holdCancelled = true;   // moved: no longer a hold ...
                if (e.x >= headerW)     // ... but a selection rectangle
                {
                    if (!marquee)
                    {
                        marquee = true;
                        marqueeBase = e.mods.isShiftDown() ? allSelected() : std::vector<std::pair<int, int>>();
                    }
                    marqueeRect = juce::Rectangle<int>(e.getMouseDownPosition(), e.getPosition());
                    auto sel = marqueeBase;
                    for (int t = 0; t < numTracks(); ++t)
                        for (int i = 0; i < (int) song.tracks[(size_t) t].clips.size(); ++i)
                        {
                            const auto& c = song.tracks[(size_t) t].clips[(size_t) i];
                            const int lane = c.lane;
                            const juce::Rectangle<int> r((int) beatToX(c.start), clipTop(t, lane), (int) wpx(c.start, c.length), clipRowH(t, lane) - 3);
                            if (r.intersects(marqueeRect) && std::find(sel.begin(), sel.end(), std::make_pair(t, i)) == sel.end())
                                sel.emplace_back(t, i);
                        }
                    extraSel.clear();
                    selectedClip = -1;
                    if (!sel.empty())
                    {
                        selectedClipTrack = sel.front().first;
                        selectedClip = sel.front().second;
                        extraSel.assign(sel.begin() + 1, sel.end());
                    }
                    repaint();
                }
            }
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
        auto pts = autoPts(autoDragTrack, autoDragLane);
        if (autoDragIdx >= 0 && autoDragIdx < (int) pts.size())
        {
            auto& p = pts[(size_t) autoDragIdx];
            double beat = juce::jmax(0.0, xToBeat((float) e.x));
            if (!e.mods.isCtrlDown())
                beat = std::round(beat / grid()) * grid();
            if (autoDragIdx > 0)
                beat = juce::jmax(beat, pts[(size_t) autoDragIdx - 1].beat);   // points keep their order
            if (autoDragIdx + 1 < (int) pts.size())
                beat = juce::jmin(beat, pts[(size_t) autoDragIdx + 1].beat);
            p.beat = beat;
            p.value = autoValueAt(autoDragTrack, autoDragLane, (float) e.y);
            if (onSetAutomation) onSetAutomation(autoDragTrack, autoDragLane, pts);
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
        const double beat = std::round(xToBeat((float) e.x) / grid()) * grid();   // snaps like the piano roll, at least one beat long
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
        groupDelta = xToBeat((float) e.x) - groupGrab;   // clips move freely: no grid, no pull towards other clips
        groupDelta = juce::jmax(groupDelta, -minStart);   // nothing moves before the song start
        // Vertically: to another track / take lane, as far as every clip still fits.
        const int curTrack = juce::jlimit(0, numTracks() - 1, trackAt(e.y));
        int dT = curTrack - groupGrabTrack;
        int minLane = 1 << 20;
        for (const auto& sel : allSelected())
            if (sel.first < numTracks() && sel.second < (int) song.tracks[(size_t) sel.first].clips.size())
            {
                dT = juce::jlimit(-sel.first, numTracks() - 1 - sel.first, dT);
                minLane = juce::jmin(minLane, song.tracks[(size_t) sel.first].clips[(size_t) sel.second].lane);
            }
        groupDTrack = dT;
        groupDLane = isCollapsed(curTrack) ? 0 : juce::jmax(-minLane, laneAtY(curTrack, e.y) - groupGrabLane);   // (a folded track has no lanes to aim at)
        if (groupDTrack == 0 && groupDLane == 0)   // sideways only: stop where a clip is in the way
            groupDelta = SongEdit::stopAtClips(song, allSelected(), groupDelta);
        repaint();
        return;
    }

    if (dragClip >= 0 && e.mouseWasDraggedSinceMouseDown() && downPos.getDistanceFrom(e.getPosition()) > 4)
    {
        dragMoving = true;
        ghostStart = juce::jmax(0.0, xToBeat((float) e.x) - dragGrab);   // clips move freely: no grid
        ghostTrack = juce::jlimit(0, numTracks() - 1, trackAt(e.y));
        ghostLane = laneAtY(ghostTrack, e.y);   // dropping on a lower take lane moves the clip there
        if (dragTrack < numTracks() && dragClip < (int) song.tracks[(size_t) dragTrack].clips.size())
        {
            const auto& dragged = song.tracks[(size_t) dragTrack].clips[(size_t) dragClip];
            if (ghostTrack == dragTrack && isCollapsed(ghostTrack))
                ghostLane = dragged.lane;   // moved along a folded track: it stays on its lane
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
    refreshSqueezed();
    if (headerDrag)
    {
        headerDrag = false;
        return;
    }
    if (secDrag >= 0)
    {
        const int k = secDrag;
        const double d = secDragDelta;
        secDrag = -1;
        secDragDelta = 0.0;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        if (d != 0.0 && onMoveSection)
            onMoveSection(k, d);
        repaint();
        return;
    }
    if (marquee)
    {
        marquee = false;
        marqueeRect = {};
        const int track = headerDownT;
        headerDownT = headerDropIdx = -1;
        downOnEmpty = false;
        headerLongFired = false;
        headerDragging = false;
        if (onSelect)
        {
            if (selectedClip >= 0)
                onSelect(selectedClipTrack, selectedClip);
            else if (track >= 0)
            {
                deselectingClip = true;   // nothing was hit: the highlight goes away, the track is not highlighted by this
                onSelect(track, -1);
                deselectingClip = false;
            }
        }
        repaint();
        return;
    }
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
        const int lane = from < numTracks() && ! isCollapsed(from) && laneCount(from) > 1 ? laneAtY(from, headerDownY) : 0;
        const bool sameLane = lane == pickedLane;   // (another lane of the highlighted track: it stays highlighted)
        if (! longPress && ! moved)
            pickedLane = lane;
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
            if (emptyPrevClip < 0 && from == armedTrack && sameLane && onToggleTrack)
                onToggleTrack(from);   // empty space on the highlighted track: take the highlight away
            else if (onSelect)
                onSelect(from, -1);
        }
        else if (from < numTracks())
        {
            // (a highlighted clip stays highlighted: clip and track are highlighted independently)
            headerPicked = true;
            if (from == armedTrack && sameLane && onToggleTrack)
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
        if (middleClipT >= 0 && !e.mouseWasDraggedSinceMouseDown() && onMiddleClickClip)
            onMiddleClickClip(middleClipT, middleClipI);   // a plain middle click on a clip
        middleClipT = middleClipI = -1;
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
        if (groupMoving && (groupDelta != 0.0 || groupDTrack != 0 || groupDLane != 0) && onMoveClips)
            onMoveClips(allSelected(), groupDelta, groupDTrack, groupDLane);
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
    if (volumeDragTrack >= 0)
        repaint();   // (the value label goes away)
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
        const double anchor = viewStart + (e.x - headerW) / ppb;   // (warped beats)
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
