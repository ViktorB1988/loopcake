#include "MixerPanel.h"
#include "Palette.h"

namespace
{
    const juce::Colour bg      { 0xff1f1629 };
    const juce::Colour card    { 0xff30243f };
    const juce::Colour armed   { 0xff40305a };
    const juce::Colour edge    { 0xff5a4670 };
    const juce::Colour text    { 0xfffbeef8 };
    const juce::Colour dim     { 0xffb9a3c4 };
    const juce::Colour control { 0xff473659 };
    const juce::Colour accent  { 0xffff85bd };
    const juce::Colour warn    { 0xffd9a43f };
    const juce::Colour hot     { 0xffff6b6b };
    const juce::Colour muted   { 0xffd9a43f };
}

void MixerPanel::paint(juce::Graphics& g)
{
    g.fillAll(bg);

    for (int t = 0; t < (int) song.tracks.size() && t < maxTracks; ++t)
    {
        const auto& tr = song.tracks[(size_t) t];
        const auto s = strip(t);

        g.setColour(t == armedTrack ? armed : card);
        g.fillRoundedRectangle(s.toFloat(), 6.0f);
        const auto tc = Palette::trackColour(t);
        g.setColour(t == armedTrack ? tc : edge);
        g.drawRoundedRectangle(s.toFloat(), 6.0f, 1.0f);

        g.setColour(tr.mute ? dim : text);
        g.setFont(14.0f);
        g.drawText(juce::String(tr.name), nameRect(t), juce::Justification::centredLeft);

        const juce::String inst = tr.instrument == Instrument::vst ? juce::String(tr.vstName)
                                : tr.instrument == Instrument::drums ? "Drum machine"
                                : tr.instrument == Instrument::piano ? "Piano" : "Synth";
        g.setColour(tc.withAlpha(0.9f));
        g.setFont(11.5f);
        g.drawText(inst, s.getX() + 8, s.getY() + 25, s.getWidth() - 16, 14, juce::Justification::centredLeft);

        // pan
        const auto p = panRect(t).toFloat();
        g.setColour(control);
        g.fillRoundedRectangle(p, 3.0f);
        const float cx = p.getCentreX(), px = cx + tr.pan * p.getWidth() * 0.5f;
        g.setColour(tc.withAlpha(tr.mute ? 0.3f : 0.85f));
        g.fillRect(juce::Rectangle<float>(juce::jmin(cx, px), p.getY(), juce::jmax(2.0f, std::abs(px - cx)), p.getHeight()));
        g.setColour(text.withAlpha(0.6f));
        g.fillRect(cx - 0.5f, p.getY() - 2.0f, 1.0f, p.getHeight() + 4.0f);
        g.setColour(dim);
        g.setFont(10.5f);
        const juce::String panText = std::abs(tr.pan) < 0.02f ? "C" : (tr.pan < 0 ? "L" : "R") + juce::String(juce::roundToInt(std::abs(tr.pan) * 100));
        g.drawText("Pan  " + panText, s.getX() + 10, s.getY() + 36 + 0, s.getWidth() - 20, 10, juce::Justification::centredRight);

        // fader track + handle
        const auto f = faderRect(t);
        g.setColour(control);
        g.fillRoundedRectangle(f.toFloat().reduced(4.0f, 0.0f), 3.0f);
        const float fy = (float) f.getBottom() - tr.volume * (float) f.getHeight();
        g.setColour(tc.withAlpha(tr.mute ? 0.3f : 0.8f));
        g.fillRoundedRectangle(juce::Rectangle<float>((float) f.getX() + 4.0f, fy, (float) f.getWidth() - 8.0f, (float) f.getBottom() - fy), 3.0f);
        g.setColour(text);
        g.fillRoundedRectangle((float) f.getX() - 4.0f, fy - 4.0f, (float) f.getWidth() + 8.0f, 8.0f, 3.0f);
        g.setColour(bg);
        g.fillRect((float) f.getX() - 2.0f, fy - 0.5f, (float) f.getWidth() + 4.0f, 1.0f);

        // meter
        const auto m = meterRect(t).toFloat();
        g.setColour(control);
        g.fillRoundedRectangle(m, 2.0f);
        const float level = juce::jlimit(0.0f, 1.0f, levels[t]);
        const float mh = m.getHeight() * level;
        g.setColour(level > 0.95f ? hot : level > 0.7f ? warn : tc);
        g.fillRect(m.getX(), m.getBottom() - mh, m.getWidth(), mh);

        // value
        g.setColour(dim);
        g.setFont(11.5f);
        const juce::String db = tr.volume < 0.001f ? juce::String("-inf") : juce::String(20.0f * std::log10(tr.volume), 1);
        g.drawText(db + " dB", s.getX(), s.getBottom() - 74, s.getWidth(), 16, juce::Justification::centred);

        // mute + effects
        const auto mr = muteRect(t);
        g.setColour(tr.mute ? muted : control);
        g.fillRoundedRectangle(mr.toFloat(), 4.0f);
        g.setColour(tr.mute ? bg : dim);
        g.setFont(12.5f);
        g.drawText("M", mr, juce::Justification::centred);

        const auto fr = fxRect(t);
        g.setColour(control);
        g.fillRoundedRectangle(fr.toFloat(), 4.0f);
        g.setColour(tr.effects.empty() ? dim : text);
        g.setFont(11.5f);
        g.drawText("FX " + juce::String((int) tr.effects.size()), fr, juce::Justification::centred);
    }

    // master strip, fixed at the right edge
    {
        const auto s = strip(masterTrack);
        g.setColour(card);
        g.fillRoundedRectangle(s.toFloat(), 6.0f);
        g.setColour(edge);
        g.drawRoundedRectangle(s.toFloat(), 6.0f, 1.0f);
        g.setColour(text);
        g.setFont(14.0f);
        g.drawText("Master", nameRect(masterTrack), juce::Justification::centredLeft);

        const auto f = faderRect(masterTrack);
        const float v = song.masterVolume;
        g.setColour(control);
        g.fillRoundedRectangle(f.toFloat().reduced(4.0f, 0.0f), 3.0f);
        const float fy = (float) f.getBottom() - v * (float) f.getHeight();
        g.setColour(accent.withAlpha(0.8f));
        g.fillRoundedRectangle(juce::Rectangle<float>((float) f.getX() + 4.0f, fy, (float) f.getWidth() - 8.0f, (float) f.getBottom() - fy), 3.0f);
        g.setColour(text);
        g.fillRoundedRectangle((float) f.getX() - 4.0f, fy - 4.0f, (float) f.getWidth() + 8.0f, 8.0f, 3.0f);
        g.setColour(bg);
        g.fillRect((float) f.getX() - 2.0f, fy - 0.5f, (float) f.getWidth() + 4.0f, 1.0f);

        const auto m = meterRect(masterTrack).toFloat();
        g.setColour(control);
        g.fillRoundedRectangle(m, 2.0f);
        const float level = juce::jlimit(0.0f, 1.0f, masterLevel);
        const float mh = m.getHeight() * level;
        g.setColour(level > 0.95f ? hot : level > 0.7f ? warn : accent);
        g.fillRect(m.getX(), m.getBottom() - mh, m.getWidth(), mh);

        g.setColour(dim);
        g.setFont(11.5f);
        const juce::String db = v < 0.001f ? juce::String("-inf") : juce::String(20.0f * std::log10(v), 1);
        g.drawText(db + " dB", s.getX(), s.getBottom() - 74, s.getWidth(), 16, juce::Justification::centred);
    }
}

MixerPanel::Hit MixerPanel::hitTest(juce::Point<int> p) const
{
    if (strip(masterTrack).contains(p))
    {
        Hit h;
        h.track = masterTrack;
        h.part = faderArea(masterTrack).expanded(0, 6).contains(p) && p.x < meterRect(masterTrack).getX() - 4 ? Part::fader : Part::name;
        return h;
    }

    for (int t = 0; t < (int) song.tracks.size() && t < maxTracks; ++t)
    {
        if (!strip(t).contains(p))
            continue;
        Hit h;
        h.track = t;
        if (muteRect(t).contains(p))                              h.part = Part::mute;
        else if (fxRect(t).contains(p))                           h.part = Part::fx;
        else if (panRect(t).expanded(2, 6).contains(p))           h.part = Part::pan;
        else if (faderArea(t).expanded(0, 6).contains(p) && p.x < meterRect(t).getX() - 4) h.part = Part::fader;
        else                                                      h.part = Part::name;
        return h;
    }
    return {};
}

void MixerPanel::setVolumeFromY(int t, int y)
{
    const auto f = faderRect(t);
    const float v = juce::jlimit(0.0f, 1.0f, (float) (f.getBottom() - y) / (float) f.getHeight());
    if (t == masterTrack) { if (onSetMaster) onSetMaster(v); }
    else if (onSetVolume) onSetVolume(t, v);
}

void MixerPanel::setPanFromX(int t, int x)
{
    const auto p = panRect(t);
    float v = juce::jlimit(-1.0f, 1.0f, ((float) (x - p.getX()) / (float) p.getWidth()) * 2.0f - 1.0f);
    if (std::abs(v) < 0.08f)
        v = 0.0f;
    if (onSetPan)
        onSetPan(t, v);
}

void MixerPanel::mouseDown(const juce::MouseEvent& e)
{
    const auto h = hitTest(e.getPosition());
    if (h.track == masterTrack)
    {
        if (h.part == Part::fader) { dragTrack = h.track; dragPart = Part::fader; setVolumeFromY(h.track, e.y); }
        return;
    }
    if (h.track < 0)
        return;
    if (onSelectTrack)
        onSelectTrack(h.track);
    switch (h.part)
    {
        case Part::mute:  if (onSetMute) onSetMute(h.track, !song.tracks[(size_t) h.track].mute); break;
        case Part::fx:    if (onOpenEffects) onOpenEffects(h.track); break;
        case Part::pan:   dragTrack = h.track; dragPart = Part::pan;   setPanFromX(h.track, e.x); break;
        case Part::fader: dragTrack = h.track; dragPart = Part::fader; setVolumeFromY(h.track, e.y); break;
        default: break;
    }
}

void MixerPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (dragTrack == masterTrack) { setVolumeFromY(dragTrack, e.y); return; }
    if (dragTrack < 0)
        return;
    if (dragPart == Part::fader)   setVolumeFromY(dragTrack, e.y);
    else if (dragPart == Part::pan) setPanFromX(dragTrack, e.x);
}

void MixerPanel::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto h = hitTest(e.getPosition());
    if (h.part == Part::fader && h.track == masterTrack) { if (onSetMaster) onSetMaster(1.0f); }
    else if (h.part == Part::fader && onSetVolume) onSetVolume(h.track, 0.8f);
    else if (h.part == Part::pan && onSetPan) onSetPan(h.track, 0.0f);
}
