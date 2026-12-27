// The categories of an instrument overview as blocks: in order, each one whole in a column, with a dot in its family's
// colour (used by the instrument list and the melody recorder).
#pragma once
#include <algorithm>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Palette.h"

namespace CategoryBlocks
{
    constexpr float gap = 8.0f, pad = 5.0f;   // between two blocks, and under a block's last entry

    struct Place { int column = 0; float y = 0.0f; };

    // Where blocks of these heights go so that the longest of `columns` columns is as short as it can be.
    inline std::vector<Place> pack(const std::vector<float>& heights, int columns, float& tallest)
    {
        std::vector<Place> places(heights.size());
        const auto flow = [&](float limit)
        {
            int column = 0;
            float y = 0.0f;
            tallest = 0.0f;
            for (size_t i = 0; i < heights.size(); ++i)
            {
                if (y > 0.0f && y + heights[i] > limit)
                {
                    ++column;
                    y = 0.0f;
                }
                places[i] = { column, y };
                tallest = juce::jmax(tallest, y + heights[i]);
                y += heights[i] + gap;
            }
            return column + 1;
        };
        float low = 0.0f, high = 0.0f;
        for (float h : heights)
        {
            low = juce::jmax(low, h);
            high += h + gap;
        }
        while (high - low > 0.5f)
        {
            const float mid = (low + high) * 0.5f;
            (flow(mid) <= juce::jmax(1, columns) ? high : low) = mid;
        }
        flow(high);
        return places;
    }

    inline juce::Colour colourOf(const juce::String& group)
    {
        struct Family { const char* name; juce::uint32 colour; };
        static const Family families[] = {
            { "Favourites", 0xffef9f27 }, { "Acid", 0xff97c459 }, { "Ambient", 0xffafa9ec }, { "Pads and strings", 0xffafa9ec },
            { "Bass", 0xffed93b1 }, { "Classic", 0xff85b7eb }, { "Leads and winds", 0xff85b7eb }, { "Cyberpunk", 0xff5dcaa5 },
            { "Dystopian", 0xfff0997b }, { "Eerie", 0xff9f8fe0 }, { "Plucked and mallets", 0xff4fc3d9 }, { "Synth brass", 0xfffac775 },
            { "Wood and brass", 0xffd9a066 }, { "Wooden percussion", 0xffd9a066 } };
        for (const auto& f : families)
            if (group == f.name)
                return juce::Colour(f.colour);
        return juce::Colour(0xff9a93a8);   // noise, plugins
    }

    inline void paintBlock(juce::Graphics& g, juce::Rectangle<float> block, float headingH, const juce::String& name, float fontSize)
    {
        g.setColour(Palette::control.withAlpha(0.28f));
        g.fillRoundedRectangle(block, 7.0f);
        g.setColour(colourOf(name));
        g.fillEllipse(block.getX() + 8.0f, block.getY() + headingH * 0.5f - 3.0f, 7.0f, 7.0f);
        g.setColour(Palette::text.withAlpha(0.85f));
        g.setFont(juce::Font(juce::FontOptions(fontSize, juce::Font::bold)));
        g.drawFittedText(name, block.withHeight(headingH).withTrimmedLeft(20.0f).withTrimmedRight(4.0f).toNearestInt(),
                         juce::Justification::centredLeft, 1, 0.8f);
    }
}
