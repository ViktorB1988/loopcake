#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// A small line drawing for each of the drum machine's 16 sounds (see engine/DrumKit.h for their order).
namespace DrumIcons
{
    inline void draw(juce::Graphics& g, int drum, juce::Rectangle<float> area, juce::Colour ink)
    {
        const float side = juce::jmin(area.getWidth(), area.getHeight());
        juce::Graphics::ScopedSaveState keep(g);
        g.addTransform(juce::AffineTransform::scale(side / 16.0f).translated(area.getCentreX() - side * 0.5f, area.getCentreY() - side * 0.5f));
        g.setColour(ink);
        juce::Path p;   // stroked at the end; everything is on a 16 x 16 grid
        const auto line = [&p](float x1, float y1, float x2, float y2) { p.startNewSubPath(x1, y1); p.lineTo(x2, y2); };
        const auto shell = [&](float x, float y, float w, float h)   // a drum seen a little from above
        {
            p.addEllipse(x, y, w, 3.6f);
            line(x, y + 1.8f, x, y + h);
            line(x + w, y + 1.8f, x + w, y + h);
            p.startNewSubPath(x, y + h);
            p.quadraticTo(x + w * 0.5f, y + h + 3.0f, x + w, y + h);
        };
        const auto cymbal = [&p](float x, float y, float w, float h)
        {
            p.startNewSubPath(x, y);
            p.quadraticTo(x + w * 0.5f, y - h, x + w, y);
            p.closeSubPath();
        };
        // (the added sounds wear the picture of their nearest relative)
        static const int like[drumSounds - drumPads] = { 0, 12, 0, 1, 1, 3, 4, 4, 9, 9, 10, 15, 2, 2, 14, 11 };
        if (drum >= drumPads && drum < drumSounds)
            drum = like[drum - drumPads];
        switch (drum)
        {
            case 0:   // kick: the bass drum from the front, on its feet
                p.addEllipse(2.0f, 1.5f, 12.0f, 12.0f);
                p.addEllipse(6.0f, 5.5f, 4.0f, 4.0f);
                line(3.5f, 12.0f, 1.5f, 15.0f);
                line(12.5f, 12.0f, 14.5f, 15.0f);
                break;
            case 1:   // snare: a flat drum with its wires
            case 13:  // the second one: with a brush over it
                shell(2.0f, 5.0f, 12.0f, 6.5f);
                for (float x = 3.5f; x < 12.0f; x += 3.0f)
                {
                    line(x, 9.8f, x + 1.5f, 12.0f);
                    line(x + 1.5f, 12.0f, x + 3.0f, 9.8f);
                }
                if (drum == 13)
                    for (float x : { 9.0f, 11.5f, 14.0f })
                        line(8.0f, 6.0f, x, 1.0f);
                break;
            case 2:   // rim: a stick across the hoop
                p.addEllipse(2.0f, 6.0f, 12.0f, 7.0f);
                line(1.0f, 14.0f, 14.5f, 2.0f);
                break;
            case 3:   // clap: two hands meeting
                p.addRoundedRectangle(2.5f, 6.0f, 5.0f, 9.0f, 2.4f);
                p.addRoundedRectangle(8.5f, 6.0f, 5.0f, 9.0f, 2.4f);
                line(8.0f, 1.0f, 8.0f, 4.0f);
                line(3.5f, 2.0f, 5.0f, 4.5f);
                line(12.5f, 2.0f, 11.0f, 4.5f);
                break;
            case 4:   // closed hi-hat: the two cymbals together
            case 5:   // open: apart
            {
                const float gap = drum == 5 ? 3.0f : 0.8f;
                cymbal(2.0f, 6.0f - gap, 12.0f, 3.0f);
                p.startNewSubPath(2.0f, 6.0f + gap);
                p.quadraticTo(8.0f, 9.5f + gap, 14.0f, 6.0f + gap);
                p.closeSubPath();
                line(8.0f, 8.0f + gap, 8.0f, 15.0f);
                line(5.0f, 15.0f, 11.0f, 15.0f);
                break;
            }
            case 6: shell(1.0f, 3.0f, 14.0f, 9.5f); break;    // toms: the lower, the bigger
            case 7: shell(2.5f, 4.0f, 11.0f, 8.0f); break;
            case 8: shell(4.0f, 5.0f, 8.0f, 6.5f); break;
            case 9:   // crash: a tilted cymbal that rings out
                p.startNewSubPath(2.0f, 9.0f);
                p.quadraticTo(6.5f, 3.0f, 14.0f, 5.0f);
                p.closeSubPath();
                line(8.0f, 7.0f, 8.0f, 15.0f);
                line(5.0f, 15.0f, 11.0f, 15.0f);
                line(2.5f, 1.5f, 4.0f, 3.5f);
                line(8.0f, 0.5f, 8.0f, 2.5f);
                line(13.5f, 1.0f, 12.0f, 3.0f);
                break;
            case 10:  // ride: a wide flat cymbal with its bell
                cymbal(0.5f, 8.0f, 15.0f, 5.0f);
                p.addEllipse(6.5f, 3.5f, 3.0f, 2.5f);
                line(8.0f, 8.0f, 8.0f, 15.0f);
                line(5.0f, 15.0f, 11.0f, 15.0f);
                break;
            case 11:  // cowbell
                p.addQuadrilateral(5.0f, 4.0f, 11.0f, 4.0f, 14.0f, 14.5f, 2.0f, 14.5f);
                p.addRoundedRectangle(6.5f, 1.0f, 3.0f, 3.0f, 1.0f);
                break;
            case 12:  // 808 kick: a deep tone
                p.addEllipse(1.5f, 1.5f, 13.0f, 13.0f);
                p.startNewSubPath(4.0f, 8.0f);
                p.quadraticTo(6.0f, 2.5f, 8.0f, 8.0f);
                p.quadraticTo(10.0f, 13.5f, 12.0f, 8.0f);
                break;
            case 14:  // conga: tall and bellied
                p.addEllipse(4.0f, 1.0f, 8.0f, 3.0f);
                p.startNewSubPath(4.0f, 2.5f);
                p.quadraticTo(1.5f, 7.0f, 5.5f, 15.0f);
                p.lineTo(10.5f, 15.0f);
                p.quadraticTo(14.5f, 7.0f, 12.0f, 2.5f);
                break;
            default:  // shaker: a tilted tube, moving
            {
                juce::Path tube;
                tube.addRoundedRectangle(5.5f, 3.0f, 5.5f, 11.0f, 2.7f);
                tube.applyTransform(juce::AffineTransform::rotation(0.7f, 8.0f, 8.5f));
                p.addPath(tube);
                line(1.0f, 4.0f, 3.0f, 2.0f);
                line(1.0f, 7.5f, 4.5f, 4.0f);
                line(12.0f, 14.5f, 15.0f, 11.5f);
                break;
            }
        }
        g.strokePath(p, juce::PathStrokeType(1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}
