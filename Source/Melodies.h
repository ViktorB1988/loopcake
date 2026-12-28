#pragma once

#include <vector>
#include <juce_core/juce_core.h>
#include "ProjectFile.h"
#include "MelodySync.h"

// "Melodies for inspiration": clips kept for all projects in one file. Each is a name and a track that holds just that
// clip (and the sound it was played with), written the same way as in a project file.
struct Melody
{
    juce::String name;
    Track sound;   // exactly one clip, at beat 0

    double from = 0.0;   // where listening starts (beats into the clip); not saved
    juce::String category;   // the user's own (empty: none)
    juce::String id;         // tells it apart on every computer it is synced to (empty: new, save() gives it one)
    bool beat = false;       // one of "Beats for inspiration"

    const Clip& clip() const { return sound.clips.front(); }
};

namespace Melodies
{
    inline juce::File file() { return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/melodies.json"); }

    inline juce::File syncFile() { return file().getSiblingFile("melodies-sync.json"); }   // what was removed, and when sorted

    // One entry of the file; false: not one this version can read.
    inline bool readEntry(const juce::var& e, Melody& m)
    {
        Song song;
        if (! ProjectFile::fromJson(juce::JSON::toString(e.getProperty("melody", {})), song) || song.tracks.empty() || song.tracks.front().clips.empty())
            return false;
        m = { e.getProperty("name", "Melody").toString(), song.tracks.front(), 0.0, e.getProperty("category", "").toString(), MelodySync::idOf(e) };
        m.beat = (bool) e.getProperty("beat", false);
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
        const auto backup = source.getSiblingFile("melodies-broken-" + juce::String::toHexString(text.hashCode64()) + ".json");
        return backup.existsAsFile() || source.copyFileTo(backup);
    }

    // False: the file could not be read; `list` stays as it is.
    inline bool load(std::vector<Melody>& list)
    {
        juce::Array<juce::var> entries;
        if (! readEntries(entries))
            return false;
        list.clear();
        for (const auto& e : entries)
            if (Melody m; readEntry(e, m))
                list.push_back(std::move(m));
        return true;
    }

    // The file as a document for the cloud. False: it cannot be read.
    inline bool readDocument(juce::var& doc)
    {
        juce::Array<juce::var> entries;
        if (! readEntries(entries))
            return false;
        for (auto& e : entries)
            if (auto* o = e.getDynamicObject())
                o->setProperty("id", MelodySync::idOf(e));
        const auto state = juce::JSON::parse(syncFile());
        doc = MelodySync::document(entries, state.getProperty("deleted", {}), (juce::int64) state.getProperty("ordered", 0));
        return true;
    }

    inline bool writeFiles(const juce::Array<juce::var>& entries, const juce::var& deleted, juce::int64 ordered)
    {
        file().getParentDirectory().createDirectory();
        if (! file().replaceWithText(juce::JSON::toString(juce::var(entries))))   // (through a temporary file)
            return false;
        auto state = MelodySync::document({}, deleted, ordered);
        state.getDynamicObject()->removeProperty("entries");
        return syncFile().replaceWithText(juce::JSON::toString(state));
    }

    // Writes the list as it is shown; `removed` are the ids the user deleted (see MelodySync::edited). Entries of the file
    // that are not in the list, such as a newer version's, are written back as they are.
    // `rewritten` are the ids whose notes or sound were edited.
    inline bool save(std::vector<Melody>& list, const juce::StringArray& removed = {}, const juce::StringArray& rewritten = {})
    {
        juce::var doc;
        if (! readDocument(doc))
            return false;
        juce::Array<juce::var> shown;
        for (auto& m : list)
        {
            if (m.id.isEmpty())
                m.id = juce::Uuid().toString();
            Song song;
            song.tracks = { m.sound };
            auto* e = new juce::DynamicObject();
            e->setProperty("id", m.id);
            e->setProperty("name", m.name);
            if (m.category.isNotEmpty())
                e->setProperty("category", m.category);
            if (m.beat)
                e->setProperty("beat", true);
            e->setProperty("melody", juce::JSON::parse(ProjectFile::toJson(song)));
            shown.add(juce::var(e));
        }
        const auto next = MelodySync::edited(doc, shown, removed, juce::Time::currentTimeMillis(), rewritten);
        return writeFiles(*next.getProperty("entries", {}).getArray(), next.getProperty("deleted", {}), (juce::int64) next.getProperty("ordered", 0));
    }

    inline bool writeDocument(const juce::var& doc)
    {
        return writeFiles(*doc.getProperty("entries", {}).getArray(), doc.getProperty("deleted", {}), (juce::int64) doc.getProperty("ordered", 0));
    }
}
