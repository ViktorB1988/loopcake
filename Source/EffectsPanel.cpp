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
    g.fillAll(bg);
    g.setColour(edge);
    g.drawRect(getLocalBounds(), 1);

    if (track < 0 || track >= (int) song.tracks.size())
        return;
    const auto& tr = song.tracks[(size_t) track];

    g.setColour(dim);
    g.setFont(12.5f);
    g.drawText("Effects on " + juce::String(tr.name) + "  (play order, left to right)", margin, 6, getWidth() - 2 * margin, 18,
               juce::Justification::left);

    for (int i = 0; i < (int) tr.effects.size(); ++i)
    {
        const auto& slot = tr.effects[(size_t) i];
        const auto& info = effectInfo(slot.type);
        const auto c = cardRect(i);

        g.setColour(card);
        g.fillRoundedRectangle(c.toFloat(), 6.0f);
        g.setColour(edge);
        g.drawRoundedRectangle(c.toFloat(), 6.0f, 1.0f);

        g.setColour(slot.bypass ? dim : text);
        g.setFont(15.0f);
        g.drawText(juce::String(i + 1) + "  " + (slot.type == EffectType::vst ? juce::String(slot.vstName) : juce::String(info.name)), c.getX() + 10, c.getY() + 6, c.getWidth() - 100, 18, juce::Justification::left);

        const auto b = bypassRect(i);
        g.setColour(slot.bypass ? trackCol : Palette::accentOn);
        g.fillRoundedRectangle(b.toFloat(), 3.0f);
        g.setColour(slot.bypass ? dim : text);
        g.setFont(11.5f);
        g.drawText(slot.bypass ? "OFF" : "ON", b, juce::Justification::centred);

        g.setColour(dim);
        g.setFont(14.0f);
        g.drawText("x", removeRect(i), juce::Justification::centred);

        if (slot.type == EffectType::vst)
        {
            const auto o = openRect(i);
            g.setColour(trackCol);
            g.fillRoundedRectangle(o.toFloat(), 4.0f);
            g.setColour(slot.bypass ? dim : text);
            g.setFont(13.0f);
            g.drawText("Open plugin window", o, juce::Justification::centred);
            continue;
        }

        for (int k = 0; k < 3; ++k)
        {
            const auto bar = barRect(i, k);
            g.setColour(dim);
            g.setFont(11.5f);
            g.drawText(info.params[k], bar.getX(), bar.getY() - 17, bar.getWidth() / 2, 14, juce::Justification::left);
            g.setColour(slot.bypass ? dim : text);
            g.drawText(effectParamText(slot.type, k, slot.p[k]), bar.getX() + bar.getWidth() / 2, bar.getY() - 17,
                       bar.getWidth() / 2, 14, juce::Justification::right);

            g.setColour(trackCol);
            g.fillRoundedRectangle(bar.toFloat(), 3.0f);
            g.setColour(slot.bypass ? off : accent);
            g.fillRoundedRectangle(bar.toFloat().withWidth(bar.getWidth() * slot.p[k]), 3.0f);
        }
    }

    if ((int) tr.effects.size() < maxEffects)
    {
        const auto c = cardRect((int) tr.effects.size());
        g.setColour(edge);
        g.drawRoundedRectangle(c.toFloat(), 6.0f, 1.0f);
        g.setColour(dim);
        g.setFont(14.0f);
        g.drawText("+ Add effect", c, juce::Justification::centred);
    }
}

EffectsPanel::Hit EffectsPanel::hitTest(juce::Point<int> p) const
{
    Hit h;
    if (track < 0 || track >= (int) song.tracks.size())
        return h;
    const int count = (int) song.tracks[(size_t) track].effects.size();

    for (int i = 0; i < count; ++i)
    {
        if (!cardRect(i).contains(p))
            continue;
        h.slot = i;
        if (bypassRect(i).contains(p))      h.part = Part::bypass;
        else if (removeRect(i).contains(p)) h.part = Part::remove;
        else if (song.tracks[(size_t) track].effects[(size_t) i].type == EffectType::vst)
        {
            if (openRect(i).contains(p)) h.part = Part::open;
        }
        else
            for (int k = 0; k < 3; ++k)
                if (barRect(i, k).expanded(2, 9).contains(p)) { h.part = Part::param; h.param = k; }
        return h;
    }

    if (count < maxEffects && cardRect(count).contains(p))
    {
        h.part = Part::add;
        h.slot = count;
    }
    return h;
}

void EffectsPanel::setParamFromX(int slot, int param, int x)
{
    const auto bar = barRect(slot, param);
    if (onParam)
        onParam(track, slot, param, juce::jlimit(0.0f, 1.0f, (float) (x - bar.getX()) / (float) bar.getWidth()));
}

void EffectsPanel::mouseDown(const juce::MouseEvent& e)
{
    const auto h = hitTest(e.getPosition());
    switch (h.part)
    {
        case Part::bypass: if (onToggleBypass) onToggleBypass(track, h.slot); break;
        case Part::remove: if (onRemove) onRemove(track, h.slot); break;
        case Part::add:    if (onAdd) onAdd(track); break;
        case Part::open:   if (onOpenPlugin) onOpenPlugin(track, h.slot); break;
        case Part::param:
            dragSlot = h.slot;
            dragParam = h.param;
            setParamFromX(h.slot, h.param, e.x);
            break;
        case Part::none: break;
    }
}

void EffectsPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (dragSlot >= 0)
        setParamFromX(dragSlot, dragParam, e.x);
}

void EffectsPanel::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto h = hitTest(e.getPosition());
    if (h.part == Part::param && onParam && track < (int) song.tracks.size())
    {
        const auto type = song.tracks[(size_t) track].effects[(size_t) h.slot].type;
        onParam(track, h.slot, h.param, effectInfo(type).defaults[h.param]);   // back to the default value
    }
}
