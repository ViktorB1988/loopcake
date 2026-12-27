#include "EffectsPanel.h"
#include "Palette.h"
#include "EffectInfo.h"

namespace
{
    const juce::Colour& bg     = Palette::bg;
    const juce::Colour& card   = Palette::card;
    const juce::Colour& edge   = Palette::edge;
    const juce::Colour& text   = Palette::text;
    const juce::Colour& dim    = Palette::dim;
    const juce::Colour& trackCol = Palette::control;
    const juce::Colour& accent = Palette::accent;
    const juce::Colour& off    = Palette::faint;
}

void EffectsPanel::paint(juce::Graphics& g)
{
    if (framed)
    {
        g.fillAll(bg);
        g.setColour(edge);
        g.drawRect(getLocalBounds(), 1);
    }

    if (track < 0 || track >= (int) song.tracks.size())
        return;
    const auto& tr = song.tracks[(size_t) track];

    g.setColour(dim);
    g.setFont(Palette::fs(11.5f));
    g.drawText((lane >= 0 ? "Effects of lane " + juce::String(lane + 1) + " on " : juce::String("Effects on ")) + juce::String(tr.name) + (list().size() > 1 ? "  -  drag a card to change the order" : ""), margin, 3, getWidth() - 2 * margin, 16,
               juce::Justification::left);

    for (int i = 0; i < (int) list().size(); ++i)
    {
        const auto& slot = list()[(size_t) i];
        const auto& info = effectInfo(slot.type);
        const auto c = cardRect(i);

        // Newly added: fades in (first 300 ms) and its border glows while it fades out.
        const double age = i == flashIndex ? juce::Time::getMillisecondCounterHiRes() - flashStartMs : 1.0e9;
        const bool fresh = age < flashMs;
        struct Layer
        {
            juce::Graphics& g; bool on;
            ~Layer() { if (on) g.endTransparencyLayer(); }
        } layer { g, fresh };
        if (fresh)
            g.beginTransparencyLayer(0.25f + 0.75f * (float) juce::jmin(1.0, age / fadeInMs));

        g.setColour(card);
        g.fillRoundedRectangle(c.toFloat(), 6.0f);
        g.setColour(edge);
        g.drawRoundedRectangle(c.toFloat(), 6.0f, 1.0f);
        if (fresh)
        {
            const float glow = 1.0f - (float) (age / flashMs);
            g.setColour(accent.withAlpha(0.9f * glow));
            g.drawRoundedRectangle(c.toFloat().reduced(0.5f), 6.0f, 2.0f);
        }

        g.setColour(slot.bypass ? dim : text);
        g.setFont(Palette::fs(15.0f));
        // Grip dots before the name, once there is an order to change: the card can be dragged there.
        const int inset = list().size() > 1 ? 12 : 0;
        if (inset > 0)
        {
            g.setColour(dim.withAlpha(0.8f));
            for (int column = 0; column < 2; ++column)
                for (int row = 0; row < 3; ++row)
                    g.fillRect(c.getX() + 9 + column * 4, c.getY() + 8 + row * 4, 2, 2);
        }
        g.setColour(slot.bypass ? dim : text);
        g.drawText(juce::String(i + 1) + "  " + (slot.type == EffectType::vst ? juce::String(slot.vstName) : juce::String(info.name)), c.getX() + 10 + inset, c.getY() + 4, c.getWidth() - 90 - inset, 18, juce::Justification::left);

        const auto b = bypassRect(i);
        g.setColour(slot.bypass ? trackCol : Palette::accentOn);
        g.fillRoundedRectangle(b.toFloat(), 3.0f);
        g.setColour(slot.bypass ? dim : text);
        g.setFont(Palette::fs(11.5f));
        g.drawText(slot.bypass ? "OFF" : "ON", b, juce::Justification::centred);

        g.setColour(dim);
        g.setFont(Palette::fs(14.0f));
        g.drawText("x", removeRect(i), juce::Justification::centred);

        if (slot.type == EffectType::vst)
        {
            const auto o = openRect(i);
            g.setColour(trackCol);
            g.fillRoundedRectangle(o.toFloat(), 4.0f);
            g.setColour(slot.bypass ? dim : text);
            g.setFont(Palette::fs(13.0f));
            g.drawText("Open plugin window", o, juce::Justification::centred);
            continue;
        }

        for (int k = 0; k < 3; ++k)
        {
            const auto bar = barRect(i, k);
            g.setColour(dim);
            g.setFont(Palette::fs(11.5f));
            g.drawText(info.params[k], c.getX() + 10, bar.getY() - 3, labelW, 14, juce::Justification::left);
            g.setColour(slot.bypass ? dim : text);
            g.drawText(effectParamText(slot.type, k, slot.p[k]), bar.getRight() + 2, bar.getY() - 3, valueW, 14, juce::Justification::right);

            g.setColour(trackCol);
            g.fillRoundedRectangle(bar.toFloat(), 3.0f);
            g.setColour(slot.bypass ? off : accent);
            g.fillRoundedRectangle(bar.toFloat().withWidth(bar.getWidth() * slot.p[k]), 3.0f);
        }
    }

    // Arrows between the effects: the sound runs through them from left to right.
    for (int i = 0; i + 1 < (int) list().size(); ++i)
    {
        const auto a = cardRect(i), b = cardRect(i + 1);
        if (a.getY() != b.getY())   // (the chain goes on in the next row)
            continue;
        const float cx = (float) (a.getRight() + b.getX()) * 0.5f, cy = (float) a.getCentreY();
        juce::Path arrow;
        arrow.startNewSubPath(cx - 5.0f, cy);
        arrow.lineTo(cx + 4.0f, cy);
        arrow.startNewSubPath(cx + 0.5f, cy - 4.5f);
        arrow.lineTo(cx + 5.0f, cy);
        arrow.lineTo(cx + 0.5f, cy + 4.5f);
        g.setColour(dim);
        g.strokePath(arrow, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    if ((int) list().size() < maxEffects && addVisible())   // the "+ Add effect" card returns once the new effect has faded in
    {
        // It fades in right after the new effect has (a quarter of a second).
        const double since = flashIndex < 0 ? 1.0e9 : juce::Time::getMillisecondCounterHiRes() - flashStartMs - fadeInMs;
        const bool fading = since < 250.0;
        if (fading)
            g.beginTransparencyLayer(juce::jlimit(0.0f, 1.0f, (float) (since / 250.0)));
        const auto c = cardRect((int) list().size());
        if (framed)
        {
            g.setColour(edge);
            g.drawRoundedRectangle(c.toFloat(), 6.0f, 1.0f);
            g.setColour(dim);
            g.setFont(Palette::fs(14.0f));
            g.drawText("Add effect", c.getX(), c.getY() + 4, c.getWidth(), 16, juce::Justification::centred);
        }
        g.setFont(Palette::fs(12.0f));
        for (int i = 0; i < addButtons(); ++i)
        {
            const auto b = addButtonRect(i);
            g.setColour(trackCol);
            g.fillRoundedRectangle(b.toFloat(), 4.0f);
            g.setColour(text);
            g.drawText(framed ? addLabel(i) : "+ " + addLabel(i), b, juce::Justification::centred);
        }
        if (fading)
            g.endTransparencyLayer();
    }

    if (moveFrom >= 0 && moveTo >= 0 && moveTo != moveFrom && moveTo < (int) list().size())
    {
        g.setColour(accent);
        g.drawRoundedRectangle(cardRect(moveTo).toFloat().reduced(1.0f), 6.0f, 2.0f);
    }
}

EffectsPanel::Hit EffectsPanel::hitTest(juce::Point<int> p) const
{
    Hit h;
    if (track < 0 || track >= (int) song.tracks.size())
        return h;
    const int count = (int) list().size();

    for (int i = 0; i < count; ++i)
    {
        if (!cardRect(i).contains(p))
            continue;
        h.slot = i;
        if (bypassRect(i).contains(p))      h.part = Part::bypass;
        else if (removeRect(i).contains(p)) h.part = Part::remove;
        else if (list()[(size_t) i].type == EffectType::vst)
        {
            if (openRect(i).contains(p)) h.part = Part::open;
        }
        else
            for (int k = 0; k < 3; ++k)
                if (barRect(i, k).expanded(2, 7).contains(p)) { h.part = Part::param; h.param = k; }
        if (h.part == Part::none)
            h.part = Part::card;
        return h;
    }

    if (count < maxEffects && addVisible() && addCardRect().contains(p))
        for (int i = 0; i < addButtons(); ++i)
            if (addButtonRect(i).contains(p))
            {
                h.part = Part::add;
                h.slot = count;
                h.param = i;
            }
    return h;
}

void EffectsPanel::setParamFromX(int slot, int param, int x)
{
    const auto bar = barRect(slot, param);
    if (onParam)
        onParam(track, slot, param, juce::jlimit(0.0f, 1.0f, (float) (x - bar.getX()) / (float) bar.getWidth()));
}

void EffectsPanel::mouseMove(const juce::MouseEvent& e)
{
    const bool movable = list().size() > 1 && hitTest(e.getPosition()).part == Part::card;
    setMouseCursor(movable ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

void EffectsPanel::mouseDown(const juce::MouseEvent& e)
{
    const auto h = hitTest(e.getPosition());
    switch (h.part)
    {
        case Part::bypass: if (onToggleBypass) onToggleBypass(track, h.slot); break;
        case Part::remove: if (onRemove) onRemove(track, h.slot); break;
        case Part::add:
            if (h.param >= builtIns) { if (onAddPlugin) onAddPlugin(track); }
            else if (onAdd) onAdd(track, (EffectType) (h.param + 1));
            break;
        case Part::open:   if (onOpenPlugin) onOpenPlugin(track, h.slot); break;
        case Part::param:
            dragSlot = h.slot;
            dragParam = h.param;
            setParamFromX(h.slot, h.param, e.x);
            break;
        case Part::card:   moveFrom = moveTo = h.slot; break;
        case Part::none: break;
    }
}

void EffectsPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (dragSlot >= 0)
        setParamFromX(dragSlot, dragParam, e.x);
    if (moveFrom >= 0)
    {
        for (int i = 0; i < (int) list().size(); ++i)
            if (cardRect(i).contains(e.getPosition()))
                moveTo = i;
        repaint();
    }
}

void EffectsPanel::mouseUp(const juce::MouseEvent&)
{
    const int from = moveFrom, to = moveTo;
    dragSlot = moveFrom = moveTo = -1;
    if (from >= 0 && to >= 0 && from != to && onMove)
        onMove(track, from, to);
    repaint();
}

void EffectsPanel::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto h = hitTest(e.getPosition());
    if (h.part == Part::param && onParam && track < (int) song.tracks.size())
    {
        const auto type = list()[(size_t) h.slot].type;
        onParam(track, h.slot, h.param, effectInfo(type).defaults[h.param]);   // back to the default value
    }
}
