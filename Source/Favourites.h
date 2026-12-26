#pragma once

#include <vector>
#include <juce_core/juce_core.h>
#include "ProjectFile.h"

// Favourite sounds, kept for all projects in one file: a name and a track without clips (instrument, sound
// settings, effects with their plugin settings, arpeggiator), written the same way as in a project file.
struct Favourite
{
    juce::String name;
    Track sound;
};

namespace Favourites
{
    inline juce::File file() { return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/favourites.json"); }

    // One entry of the file; false: not one this version can read.
    inline bool readEntry(const juce::var& e, Favourite& f)
    {
        Song song;
        if (! ProjectFile::fromJson(juce::JSON::toString(e.getProperty("sound", {})), song) || song.tracks.empty())
            return false;
        f = { e.getProperty("name", "Favourite").toString(), song.tracks.front() };
        return true;
    }

    // The entries of the file. False: it is there but cannot be read (or is broken and cannot be set aside), so writing
    // would lose it. A broken file is copied next to itself first, once per content.
    inline bool readEntries(juce::Array<juce::var>& entries)
    {
        entries.clear();
        const auto source = file();
        if (! source.exists())
            return true;
        juce::FileInputStream in(source);
        if (! in.openedOk())
            return false;
        const auto text = in.readEntireStreamAsString();
        if (in.getStatus().failed())
            return false;
        const auto parsed = juce::JSON::parse(text);
        if (auto* list = parsed.getArray())
        {
            entries = *list;
            return true;
        }
        if (text.trim().isEmpty())
            return true;
        const auto backup = source.getSiblingFile("favourites-broken-" + juce::String::toHexString(text.hashCode64()) + ".json");
        return backup.existsAsFile() || source.copyFileTo(backup);
    }

    // False: the file could not be read; `list` stays as it is.
    inline bool load(std::vector<Favourite>& list)
    {
        juce::Array<juce::var> entries;
        if (! readEntries(entries))
            return false;
        list.clear();
        for (const auto& e : entries)
            if (Favourite f; readEntry(e, f))
                list.push_back(std::move(f));
        return true;
    }

    // Entries of the file that cannot be read (a newer version's, say) are written back as they are.
    inline bool save(const std::vector<Favourite>& list)
    {
        juce::Array<juce::var> old, entries;
        if (! readEntries(old))
            return false;
        for (const auto& f : list)
        {
            Song song;
            song.tracks = { f.sound };
            auto* e = new juce::DynamicObject();
            e->setProperty("name", f.name);
            e->setProperty("sound", juce::JSON::parse(ProjectFile::toJson(song)));
            entries.add(juce::var(e));
        }
        for (const auto& e : old)
            if (Favourite f; ! readEntry(e, f))
                entries.add(e);
        file().getParentDirectory().createDirectory();
        return file().replaceWithText(juce::JSON::toString(juce::var(entries)));   // (through a temporary file)
    }
}
