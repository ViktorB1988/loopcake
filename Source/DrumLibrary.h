#pragma once

#include <juce_core/juce_core.h>
#include "../engine/DrumKit.h"

// The app's one drum kit, kept in drumkit.json next to the melodies: the order of the pads in the Beat builder (and on
// the Launchkey), which sound each of the 16 notes plays, and the drums made by hand ("My drums").
struct CustomDrum
{
    juce::String id, name;
    DrumSound sound;
};

class DrumLibrary
{
public:
    static juce::File& file()   // (tests point it elsewhere before the first use)
    {
        static juce::File f = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/drumkit.json");
        return f;
    }

    std::vector<CustomDrum> drums;
    juce::String slot[drumPads];   // per note: "" its own sound, "b<n>" built-in drum n, else the id of a custom drum

    DrumLibrary() { load(); }

    // The note's place among the pads: 0..7 the top row, 8..15 the bottom one.
    int drumAt(int place) const { return order[place]; }
    void move(int from, int to)
    {
        if (from == to || from < 0 || to < 0 || from >= drumPads || to >= drumPads)
            return;
        const int drum = order[from];
        if (from < to)
            for (int i = from; i < to; ++i) order[i] = order[i + 1];
        else
            for (int i = from; i > to; --i) order[i] = order[i - 1];
        order[to] = drum;
        save();
    }

    const CustomDrum* custom(const juce::String& id) const
    {
        for (const auto& d : drums)
            if (d.id == id)
                return &d;
        return nullptr;
    }
    DrumSound sound(int drum) const
    {
        if (const auto* d = custom(slot[drum]))
            return d->sound;
        DrumSound s;
        s.base = slot[drum].startsWith("b") ? juce::jlimit(0, drumSounds - 1, slot[drum].substring(1).getIntValue()) : drum;
        return s;
    }
    juce::String name(int drum) const
    {
        if (const auto* d = custom(slot[drum]))
            return d->name;
        return drumName(sound(drum).base);
    }

    void assign(int drum, const juce::String& ref)
    {
        slot[drum] = ref == "b" + juce::String(drum) ? juce::String() : ref;
        apply();
        save();
    }
    // Keeps what the editor made and puts it on the note. A note that already plays a custom drum changes that drum.
    void store(int drum, const juce::String& newName, const DrumSound& s)
    {
        for (auto& d : drums)
            if (d.id == slot[drum])
            {
                d.name = newName;
                d.sound = s;
                apply();
                save();
                return;
            }
        const juce::String id = "d" + juce::Uuid().toString();
        drums.push_back({ id, newName, s });
        assign(drum, id);
    }
    void remove(const juce::String& id)
    {
        drums.erase(std::remove_if(drums.begin(), drums.end(), [&](const CustomDrum& d) { return d.id == id; }), drums.end());
        for (auto& ref : slot)
            if (ref == id)
                ref.clear();
        apply();
        save();
    }

    // Gives the engines the kit (also: back to it after trying something out).
    void apply() const
    {
        for (int i = 0; i < drumPads; ++i)
            drumkit::set(i, sound(i));
    }

private:
    int order[drumPads] = { 4, 5, 6, 7, 12, 13, 14, 15, 0, 1, 2, 3, 8, 9, 10, 11 };   // the keyboard's own drum layout

    void load()
    {
        const auto v = juce::JSON::parse(file().loadFileAsString());
        if (const auto* list = v.getProperty("drums", {}).getArray())
            for (const auto& d : *list)
            {
                CustomDrum c;
                c.id = d.getProperty("id", "").toString();
                c.name = d.getProperty("name", "").toString();
                const auto num = [&](const char* key, double fallback, double lo, double hi)
                {
                    return (float) juce::jlimit(lo, hi, (double) d.getProperty(key, fallback));
                };
                c.sound.base = (int) num("base", 0, 0, drumSounds - 1);
                c.sound.tune = num("tune", 0, -24, 12);
                c.sound.length = num("length", 1, 0.25, 3);
                c.sound.bright = num("bright", 1, 0, 1);
                c.sound.click = num("click", 0, 0, 1);
                c.sound.level = num("level", 1, 0, 1.5);
                if (c.id.isNotEmpty())
                    drums.push_back(c);
            }
        if (const auto* list = v.getProperty("slots", {}).getArray())
            for (int i = 0; i < juce::jmin(drumPads, list->size()); ++i)
                slot[i] = (*list)[i].toString();
        if (const auto* list = v.getProperty("order", {}).getArray(); list != nullptr && list->size() == drumPads)
        {
            int read[drumPads], seen = 0;
            for (int i = 0; i < drumPads; ++i)
            {
                read[i] = juce::jlimit(0, drumPads - 1, (int) (*list)[i]);
                seen |= 1 << read[i];
            }
            if (seen == 0xffff)   // every note once
                std::copy(read, read + drumPads, order);
        }
        apply();
    }
    void save() const
    {
        juce::Array<juce::var> list, slots, places;
        for (const auto& d : drums)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty("id", d.id);
            o->setProperty("name", d.name);
            o->setProperty("base", d.sound.base);
            o->setProperty("tune", d.sound.tune);
            o->setProperty("length", d.sound.length);
            o->setProperty("bright", d.sound.bright);
            o->setProperty("click", d.sound.click);
            o->setProperty("level", d.sound.level);
            list.add(juce::var(o));
        }
        for (int i = 0; i < drumPads; ++i)
        {
            slots.add(slot[i]);
            places.add(order[i]);
        }
        auto* root = new juce::DynamicObject();
        root->setProperty("drums", list);
        root->setProperty("slots", slots);
        root->setProperty("order", places);
        file().getParentDirectory().createDirectory();
        file().replaceWithText(juce::JSON::toString(juce::var(root)));
    }
};

inline DrumLibrary& drumLibrary()
{
    static DrumLibrary library;
    return library;
}
