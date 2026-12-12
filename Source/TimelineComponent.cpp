#include "TimelineComponent.h"
#include "Palette.h"

namespace
{
    const juce::Colour bg       { 0xff2b1f38 };
    const juce::Colour laneBg   { 0xff36294a };
    const juce::Colour laneArm  { 0xff40305a };
    const juce::Colour text     { 0xfffbeef8 };
    const juce::Colour dim      { 0xffb9a3c4 };
    const juce::Colour track    { 0xff473659 };
    const juce::Colour gridBeat { 0xff7a62a0 };
    const juce::Colour gridSub  { 0xff5f4a82 };
    const juce::Colour gridBar  { 0xffb89ad8 };
    const juce::Colour accent   { 0xffff85bd };
    const juce::Colour play     { 0xfffff0b8 };
    const juce::Colour rec      { 0xffff6b6b };
    const juce::Colour muted    { 0xffd9a43f };
}

TimelineComponent::TimelineComponent(const Song& s, Sequencer& q) : song(s), sequencer(q)
{
    nameEditor.setColour(juce::TextEditor::backgroundColourId, bg);
    nameEditor.setColour(juce::TextEditor::textColourId, text);
    nameEditor.setColour(juce::TextEditor::outlineColourId, accent);
    nameEditor.setColour(juce::TextEditor::focusedOutlineColourId, accent);
    nameEditor.setFont(juce::FontOptions(14.0f));
    nameEditor.setIndents(3, 0);
    nameEditor.setBorder({ 0, 0, 0, 0 });
    nameEditor.onReturnKey = [this] { commitRename(); };
    nameEditor.onEscapeKey = [this] { renamingTrack = -1; nameEditor.setVisible(false); if (auto* p = getParentComponent()) p->grabKeyboardFocus(); };
    nameEditor.onFocusLost = [this] { commitRename(); };
    addChildComponent(nameEditor);
}

void TimelineComponent::scrollToPlayhead()
{
    const double beat = sequencer.getPositionBeats();
    const double visible = (getWidth() - headerW) / ppb;
    if (beat < viewStart || beat > viewStart + visible - 0.5)
        viewStart = juce::jmax(minViewStart, std::floor(beat / 4.0) * 4.0 - 4.0);   // one bar of context before it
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

void TimelineComponent::commitRename()
{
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

void TimelineComponent::paint(juce::Graphics& g)
{
    const int w = getWidth();
    const int n = numTracks();
    const int bottom = laneTop(n);
    g.fillAll(bg);

    for (int t = 0; t < n; ++t)
    {
        g.setColour(t == armedTrack ? laneArm.brighter(0.1f) : laneBg.darker(0.35f));   // active lane brighter, others darker
        g.fillRect(headerW, laneTop(t), w - headerW, laneHeight(t) - 1);
    }

    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(headerW, 0, w - headerW, getHeight());

        const auto first = (juce::int64) std::floor(viewStart);
        const auto last = (juce::int64) std::ceil(xToBeat((float) w));
        const int labelStep = juce::jmax(1, (int) std::ceil(36.0 / (4.0 * ppb)));   // keep bar numbers from overlapping
        g.setFont(12.0f);
        // Finer grid (the snap setting) between the beats when there is room for it.
        if (clipSnap < 1.0 && clipSnap * ppb >= 7.0)
        {
            g.setColour(gridSub);
            for (double b = (double) first; b <= (double) last; b += clipSnap)
                if (std::abs(b - std::round(b)) > 1.0e-6)
                    g.drawVerticalLine((int) beatToX(b), (float) rulerH, (float) getHeight());
        }

        for (auto b = first; b <= last; ++b)
        {
            const float x = beatToX((double) b);
            const bool bar = (((b % 4) + 4) % 4) == 0;
            if (!bar && ppb < 10.0)
                continue;   // zoomed far out: bar lines only
            g.setColour(bar ? gridBar : gridBeat);
            g.drawVerticalLine((int) x, bar ? 0.0f : (float) rulerH, (float) getHeight());
            if (bar && b >= 0 && (b / 4) % labelStep == 0)
            {
                g.setColour(dim);
                g.drawText(juce::String(b / 4 + 1), (int) x + 4, 4, 40, 18, juce::Justification::left);
            }
        }

        // Below the last track the grid is only a faint hint.
        g.setColour(bg.withAlpha(0.9f));
        g.fillRect(headerW, bottom, w - headerW, getHeight() - bottom);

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
        auto noteY = [&](int pitch, int t)
        {
            const float top = (float) laneTop(t) + 14.0f, height = (float) laneHeight(t) - 32.0f;
            return top + height * (1.0f - ((float) pitch - base) / span);
        };

        // Clips
        for (int t = 0; t < n; ++t)
        {
            const auto& clips = song.tracks[(size_t) t].clips;
            for (int i = 0; i < (int) clips.size(); ++i)
            {
                const auto& clip = clips[(size_t) i];
                const float x0 = beatToX(clip.start), x1 = beatToX(clip.start + clip.length);
                const juce::Rectangle<float> r(x0, (float) laneTop(t), x1 - x0, (float) laneHeight(t) - 5.0f);
                const bool selected = (t == selectedClipTrack && i == selectedClip);
                const bool beingMoved = dragMoving && t == dragTrack && i == dragClip;
                const float alpha = (song.tracks[(size_t) t].mute ? 0.4f : 1.0f) * (beingMoved ? 0.4f : 1.0f)
                                    * (t == armedTrack ? 1.0f : 0.5f);   // inactive tracks are dimmed

                const auto tc = Palette::trackColour(t);
                g.setColour(tc.withAlpha(selected ? 0.42f : (t == armedTrack ? 0.18f : 0.07f) * alpha));
                g.fillRoundedRectangle(r, 4.0f);
                if (selected)
                {
                    g.setColour(text);   // clean outline, drawn inside the clip so nothing is cut off at the edges
                    g.drawRoundedRectangle(r.reduced(1.25f), 4.0f, 2.0f);
                }
                else
                {
                    g.setColour(tc.withAlpha(0.7f * alpha));
                    g.drawRoundedRectangle(r, 4.0f, 1.0f);
                }

                if (clip.patternLength > 0.0)
                {
                    // Looped clip: faint dividers where the pattern repeats, and a loop mark.
                    g.setColour(tc.withAlpha(0.35f * alpha));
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
                    g.setColour(tc.brighter(0.2f).withAlpha(0.75f * alpha));
                    g.fillPath(icing);
                }

                if (!isCollapsed(t))
                forEachClipNote(clip, [&](double ns, double nlen, const Note& note)
                {
                    const bool sounding = playing && !song.tracks[(size_t) t].mute && head >= ns && head < ns + nlen;
                    const float ny = noteY(note.pitch, t);
                    g.setColour(sounding ? juce::Colours::white : Palette::pitchColour(note.pitch).withAlpha(alpha));
                    const float thick = (sounding ? 6.0f : 3.0f) + 3.0f * note.velocity;   // louder = chunkier sprinkle
                    const float w = juce::jmax(3.0f, (float) (nlen * ppb));
                    g.fillRoundedRectangle(beatToX(ns), ny - thick * 0.5f + 2.0f, w, thick, juce::jmin(thick, w) * 0.5f);
                });
            }
        }

        // Volume automation lines (a line from the first to the last point, flat outside them).
        for (int t = 0; t < n; ++t)
        {
            const auto& pts = song.tracks[(size_t) t].volumeAuto;
            if ((pts.empty() && !autoEdit[t]) || isCollapsed(t))
                continue;
            const auto col = Palette::trackColour(t).brighter(0.3f);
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
            g.setColour(col.withAlpha(autoEdit[t] ? 0.95f : 0.45f));
            g.strokePath(line, juce::PathStrokeType(autoEdit[t] ? 2.0f : 1.5f));
            if (autoEdit[t])
                for (auto& p : pts)
                {
                    g.setColour(col);
                    g.fillEllipse(beatToX(p.beat) - 4.5f, autoY(t, p.value) - 4.5f, 9.0f, 9.0f);
                    g.setColour(bg);
                    g.drawEllipse(beatToX(p.beat) - 4.5f, autoY(t, p.value) - 4.5f, 9.0f, 9.0f, 1.0f);
                }
        }

        // Clip edge being trimmed: outline of the new extent.
        if (trimMode != 0 && dragTrack < n)
        {
            const juce::Rectangle<float> r(beatToX(trimStart), (float) laneTop(dragTrack),
                                           (float) ((trimEnd - trimStart) * ppb), (float) laneHeight(dragTrack) - 5.0f);
            g.setColour(text.withAlpha(0.15f));
            g.fillRoundedRectangle(r, 4.0f);
            g.setColour(text);
            g.drawRoundedRectangle(r, 4.0f, 1.5f);
        }

        // Clip being dragged: outline where it will land.
        if (dragMoving && dragTrack < n && dragClip < (int) song.tracks[(size_t) dragTrack].clips.size())
        {
            const auto& clip = song.tracks[(size_t) dragTrack].clips[(size_t) dragClip];
            const juce::Rectangle<float> r(beatToX(ghostStart), (float) laneTop(ghostTrack),
                                           (float) (clip.length * ppb), (float) laneHeight(ghostTrack) - 5.0f);
            g.setColour(text.withAlpha(0.15f));
            g.fillRoundedRectangle(r, 4.0f);
            g.setColour(text);
            g.drawRoundedRectangle(r, 4.0f, 1.5f);
        }

        // Take being recorded: grows with the playhead, notes appear as you play them.
        if (showLive && head >= liveStart && armedTrack < n)
        {
            const juce::Rectangle<float> r(beatToX(liveStart), (float) laneTop(armedTrack),
                                           beatToX(head) - beatToX(liveStart), (float) laneHeight(armedTrack) - 5.0f);
            g.setColour(rec.withAlpha(0.12f));
            g.fillRoundedRectangle(r, 4.0f);
            g.setColour(rec.withAlpha(0.7f));
            g.drawRoundedRectangle(r, 4.0f, 1.0f);

            g.setColour(rec);
            for (auto& note : liveNotes)
                g.fillRect(beatToX(note.start), noteY(note.pitch, armedTrack),
                           juce::jmax(2.0f, (float) (note.length * ppb)), 4.0f);
        }

        // Playhead
        const float px = beatToX(head);

        // Keys currently held on the controller, shown at the playhead in the armed track.
        if (armedTrack < n)
        {
            const double nowMs = juce::Time::getMillisecondCounterHiRes();
            for (int p = 0; p < 128; ++p)
                if (sequencer.isNoteHeld(p))
                {
                    if (sequencer.isRecording() || heldSince[p] == 0.0)
                    {
                        g.setColour(juce::Colours::white);
                        g.fillRoundedRectangle(px - 7.0f, noteY(p, armedTrack) - 1.0f, 14.0f, 6.0f, 2.0f);
                    }
                    else
                    {
                        // Not recording: the note grows to the right for as long as the key is held, then disappears.
                        const double beats = (nowMs - heldSince[p]) / 1000.0 * song.bpm / 60.0;
                        const float x0 = beatToX(heldStartBeat[p]);
                        const float w = juce::jmax(6.0f, (float) (beats * ppb));
                        g.setColour(Palette::pitchColour(p));
                        g.fillRoundedRectangle(x0, noteY(p, armedTrack) - 1.0f, w, 6.0f, 3.0f);
                    }
                }
        }

        // Position line: 2 px with a dark edge so it stays visible on top of a bar line.
        const int ix = (int) px;
        g.setColour(bg.darker(0.6f).withAlpha(0.85f));
        g.fillRect(ix - 2, 0, 5, bottom);
        g.setColour(sequencer.isRecording() ? rec : play);
        g.fillRect(ix - 1, 0, 2, bottom);
    }

    // Empty area below the lanes: a hint instead of a blank void.
    if (bottom < getHeight() - 30)
    {
        g.setColour(dim.withAlpha(0.6f));
        g.setFont(13.0f);
        g.drawText("T adds a track   -   I changes the instrument   -   R records on the armed track",
                   headerW, bottom + 10, w - headerW, 20, juce::Justification::centred);
    }

    // Track headers
    g.setColour(bg);
    g.fillRect(0, 0, headerW, getHeight());
    for (int t = 0; t < n; ++t)
    {
        const auto& tr = song.tracks[(size_t) t];
        const int top = laneTop(t);
        if (t == armedTrack)
        {
            g.setColour(juce::Colour(0xff45345f));   // active header: a little lighter, still purple
            g.fillRect(0, top, headerW - 1, laneHeight(t) - 1);
            g.setColour(sequencer.isRecording() ? rec : Palette::trackColour(t));
            g.fillRect(0, top, 4, laneHeight(t) - 1);   // arm marker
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
                g.setFont(13.0f);
                g.drawText(juce::String(tr.name), nameRect(t), juce::Justification::left);
            }
            const auto mc = muteRect(t);
            g.setColour(tr.mute ? muted : track);
            g.fillRoundedRectangle(mc.toFloat(), 3.0f);
            g.setColour(tr.mute ? bg : dim);
            g.setFont(12.0f);
            g.drawText("M", mc, juce::Justification::centred);
            continue;
        }

        {
            const auto pr = arpRect(t).toFloat();
            const bool aon = tr.arp.on;
            g.setColour(aon ? accent : juce::Colour(0xff473659));
            g.fillRoundedRectangle(pr, 3.0f);
            g.setColour(aon ? bg : dim);
            g.setFont(9.5f);
            g.drawText("ARP", pr, juce::Justification::centred);
        }
        {
            const auto ar = autoRect(t).toFloat();
            const bool on = autoEdit[t], has = !tr.volumeAuto.empty();
            g.setColour(on ? accent : juce::Colour(0xff473659));
            g.fillRoundedRectangle(ar, 3.0f);
            juce::Path ramp;   // little "volume line" icon
            ramp.startNewSubPath(ar.getX() + 3.0f, ar.getBottom() - 4.0f);
            ramp.lineTo(ar.getX() + 8.0f, ar.getBottom() - 8.0f);
            ramp.lineTo(ar.getX() + 11.0f, ar.getBottom() - 6.0f);
            ramp.lineTo(ar.getRight() - 3.0f, ar.getY() + 4.0f);
            g.setColour(on ? bg : has ? accent : dim);
            g.strokePath(ramp, juce::PathStrokeType(1.6f));
        }

        if (renamingTrack != t)
        {
            g.setColour(tr.mute ? dim : text);
            g.setFont(14.0f);
            g.drawText(juce::String(tr.name), nameRect(t), juce::Justification::left);
        }

        if (laneHeight(t) >= 56)
        {
            g.setColour(Palette::trackColour(t).withAlpha(0.9f));
            g.setFont(11.5f);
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
            g.setFont(10.5f);
            g.drawText("ENV", er, juce::Justification::centred);

            const auto fr = fxRect(t);
            g.setColour(track);
            g.fillRoundedRectangle(fr.toFloat(), 3.0f);
            g.setColour(tr.effects.empty() ? dim : text);
            g.setFont(10.5f);
            g.drawText(tr.effects.empty() ? juce::String("+ FX") : "FX " + juce::String((int) tr.effects.size()), fr, juce::Justification::centred);
        }

        const auto m = muteRect(t);
        g.setColour(tr.mute ? muted : track);
        g.fillRoundedRectangle(m.toFloat(), 3.0f);
        g.setColour(tr.mute ? bg : dim);
        g.setFont(12.0f);
        g.drawText("M", m, juce::Justification::centred);

        const auto v = volumeRect(t);
        g.setColour(track);
        g.fillRoundedRectangle(v.toFloat(), 3.0f);
        g.setColour(tr.mute ? dim.withAlpha(0.5f) : Palette::trackColour(t));
        g.fillRoundedRectangle(v.toFloat().withWidth(v.getWidth() * tr.volume), 3.0f);

        // Pan: fills from the centre towards the side it is turned to.
        const auto pr = panRect(t).toFloat();
        g.setColour(track);
        g.fillRoundedRectangle(pr, 3.0f);
        g.setColour(tr.mute ? dim.withAlpha(0.5f) : Palette::trackColour(t).withAlpha(0.8f));
        const float cx = pr.getCentreX(), px = cx + tr.pan * pr.getWidth() * 0.5f;
        g.fillRect(juce::Rectangle<float>(juce::jmin(cx, px), pr.getY(), juce::jmax(2.0f, std::abs(px - cx)), pr.getHeight()));
        g.setColour(text.withAlpha(0.6f));
        g.fillRect(cx - 0.5f, pr.getY() - 2.0f, 1.0f, pr.getHeight() + 4.0f);

        if (showFilters(t))
        {
            const bool synth = tr.instrument == Instrument::synth;
            const char* names[2] = { synth ? "Cutoff" : "Tone", synth ? "Res" : "Decay" };
            const float vals[2] = { tr.cutoff, tr.resonance };
            for (int k = 0; k < 2; ++k)
            {
                const auto f = filterRect(t, k);
                g.setColour(track);
                g.fillRoundedRectangle(f.toFloat(), 3.0f);
                g.setColour(Palette::trackColour(t).withAlpha(tr.mute ? 0.25f : 0.55f));
                g.fillRoundedRectangle(f.toFloat().withWidth(f.getWidth() * vals[k]), 3.0f);
                g.setColour(text);
                g.setFont(11.0f);
                g.drawText(names[k], f.reduced(5, 0), juce::Justification::centredLeft);
            }
        }

        // level meter: thin bar along the bottom of the header
        {
            const float lv = juce::jlimit(0.0f, 1.0f, t < maxTracks ? meterLevels[t] : 0.0f);
            const juce::Rectangle<float> mr(8.0f, (float) (top + laneHeight(t) - 6), (float) headerW - 18.0f, 3.0f);
            g.setColour(track);
            g.fillRoundedRectangle(mr, 1.5f);
            g.setColour(lv > 0.95f ? rec : lv > 0.7f ? muted : Palette::trackColour(t));
            g.fillRoundedRectangle(mr.withWidth(mr.getWidth() * lv), 1.5f);
        }

    }
    // Clear separation between tracks: a dark band (with a thin edge) under every lane and header.
    for (int t = 0; t < n; ++t)
    {
        const int y = laneTop(t) + laneHeight(t) - 5;
        g.setColour(bg.darker(0.5f));
        g.fillRect(0, y, w, 5);
        g.setColour(gridBar.withAlpha(0.5f));
        g.drawHorizontalLine(y, 0.0f, (float) w);
    }
    // The active track gets an outline around its header and lane.
    if (armedTrack >= 0 && armedTrack < n)
    {
        g.setColour((sequencer.isRecording() ? rec : accent).withAlpha(0.45f));
        g.drawRect(0, laneTop(armedTrack), w, laneHeight(armedTrack) - 4, 1);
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
        g.setFont(juce::Font(juce::FontOptions(72.0f, juce::Font::bold)));
        g.drawText(juce::String(countdown), box.toNearestInt().translated(0, -6), juce::Justification::centred);
        g.setColour(dim);
        g.setFont(12.5f);
        g.drawText("get ready to bake", box.toNearestInt().translated(0, 44), juce::Justification::centred);
    }

    if (numTracks() < maxTracks)
    {
        g.setColour(dim);
        g.setFont(12.5f);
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
        g.setFont(9.5f);
        g.drawText("Master", m.toNearestInt(), juce::Justification::centred);
    }
}

void TimelineComponent::setFilterFromX(int t, int which, int x)
{
    const auto f = filterRect(t, which);
    if (onSetFilter)
        onSetFilter(t, which, juce::jlimit(0.0f, 1.0f, (float) (x - f.getX()) / (float) f.getWidth()));
}

void TimelineComponent::setPanFromX(int t, int x)
{
    const auto p = panRect(t);
    float v = juce::jlimit(-1.0f, 1.0f, ((float) (x - p.getX()) / (float) p.getWidth()) * 2.0f - 1.0f);
    if (std::abs(v) < 0.08f)
        v = 0.0f;   // snaps to the centre
    if (onSetPan)
        onSetPan(t, v);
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
    for (int i = (int) clips.size(); --i >= 0;)
    {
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

void TimelineComponent::mouseDown(const juce::MouseEvent& e)
{
    if (renamingTrack >= 0)
        commitRename();

    const int t = trackAt(e.y);
    downPos = e.getPosition();

    if (e.x >= headerW && t >= 0 && t < numTracks() && autoEdit[t] && !isCollapsed(t) && e.y >= rulerH)   // editing the volume line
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
        if (t < 0 && numTracks() < maxTracks)
        {
            if (onAddTrack) onAddTrack();
            return;
        }
        if (t < 0 || t >= numTracks())
            return;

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
            if (onOpenArp)
                onOpenArp(t, arpRect(t).translated(getScreenX(), getScreenY()));
            return;
        }

        if (!isCollapsed(t) && !e.mods.isPopupMenu() && autoRect(t).contains(e.getPosition()))
        {
            autoEdit[t] = !autoEdit[t];   // edit this track's volume line
            repaint();
            return;
        }

        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem(2, "Change instrument...");
            menu.addItem(3, "Rename");

            // Adjust key: moves the whole track so that its detected key becomes the chosen one.
            static const char* names[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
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
            menu.addItem(1, "Delete track", numTracks() > 1);
            menu.showMenuAsync(juce::PopupMenu::Options(), [this, t, tonic, isMinor](int result)
            {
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
            });
            return;
        }

        if (muteRect(t).contains(e.getPosition()))
        {
            if (onSetMute)
                onSetMute(t, !song.tracks[(size_t) t].mute);
        }
        else if (!isCollapsed(t) && panRect(t).expanded(2, 5).contains(e.getPosition()))
        {
            panDragTrack = t;
            setPanFromX(t, e.x);
        }
        else if (!isCollapsed(t) && volumeRect(t).expanded(2, 5).contains(e.getPosition()))
        {
            volumeDragTrack = t;
            setVolumeFromX(t, e.x);
        }
        else if (showFilters(t) && filterRect(t, 0).expanded(2, 2).contains(e.getPosition()))
        {
            filterDragTrack = t; filterDragWhich = 0;
            setFilterFromX(t, 0, e.x);
        }
        else if (showFilters(t) && filterRect(t, 1).expanded(2, 2).contains(e.getPosition()))
        {
            filterDragTrack = t; filterDragWhich = 1;
            setFilterFromX(t, 1, e.x);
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
            selectedClip = -1;
            if (onSelect)
                onSelect(t, -1);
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
        for (int i = (int) clips.size(); --i >= 0;)
            if (beat >= clips[(size_t) i].start && beat < clips[(size_t) i].start + clips[(size_t) i].length)
            {
                selectedClip = i;
                dragTrack = t;
                dragClip = i;
                dragGrab = beat - clips[(size_t) i].start;
                ghostTrack = t;
                ghostStart = clips[(size_t) i].start;
                break;
            }
        if (onSelect)
            onSelect(t, selectedClip);
    }
    repaint();
}

void TimelineComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.x < headerW)
    {
        const int t = trackAt(e.y);
        if (t < 0 || t >= numTracks())
            return;
        if (nameRect(t).contains(e.getPosition()))
            beginRename(t);
        else if (panRect(t).expanded(2, 5).contains(e.getPosition()) && onSetPan)
            onSetPan(t, 0.0f);   // double-click the pan bar to centre it
        else if (volumeRect(t).expanded(2, 5).contains(e.getPosition()) && onSetVolume)
            onSetVolume(t, 0.8f);   // double-click the level bar to reset it
        return;
    }

    if (e.y >= rulerH && selectedClip >= 0 && onOpenClip)
        onOpenClip();
}

void TimelineComponent::mouseDrag(const juce::MouseEvent& e)
{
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
    if (panDragTrack >= 0)
    {
        setPanFromX(panDragTrack, e.x);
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

    if (dragClip >= 0 && e.mouseWasDraggedSinceMouseDown() && downPos.getDistanceFrom(e.getPosition()) > 4)
    {
        dragMoving = true;
        ghostStart = juce::jmax(0.0, std::round((xToBeat((float) e.x) - dragGrab) / clipSnap) * clipSnap);   // snaps like the piano roll
        ghostTrack = juce::jlimit(0, numTracks() - 1, trackAt(e.y));
        if (dragTrack < numTracks() && dragClip < (int) song.tracks[(size_t) dragTrack].clips.size())
            ghostStart = freeClipStart(song.tracks[(size_t) ghostTrack].clips, ghostStart,
                                       song.tracks[(size_t) dragTrack].clips[(size_t) dragClip].length,
                                       ghostTrack == dragTrack ? dragClip : -1);   // never on top of another clip
        repaint();
        return;
    }

    if (draggingHead)
        seekTo((float) e.x, e.mouseDownPosition.y < rulerH ? 1.0 : 0.25);
}

void TimelineComponent::mouseUp(const juce::MouseEvent&)
{
    autoDragTrack = -1;
    autoDragIdx = -1;
    volumeDragTrack = -1;
    masterDrag = false;
    panDragTrack = -1;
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
        if ((ghostTrack != dragTrack || ghostStart != oldStart) && onMoveClip)
            onMoveClip(dragTrack, dragClip, ghostTrack, ghostStart);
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
    else
    {
        const float d = wheel.deltaX != 0.0f ? -wheel.deltaX : wheel.deltaY;
        viewStart = juce::jmax(minViewStart, viewStart - d * 8.0);
    }
    repaint();
}
