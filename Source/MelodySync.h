// Keeping the "Melodies for inspiration" of several computers the same through the cloud service (/api/melodies).
// A document is { entries: [ {id, changed, name, ...} ], deleted: { id: time }, ordered: time }: the entries of
// melodies.json, what was removed from them, and when their order was last changed by hand.
#pragma once
#include <juce_core/juce_core.h>
#include "Cloud.h"

namespace MelodySync
{
    inline juce::var document(const juce::Array<juce::var>& entries, const juce::var& deleted, juce::int64 ordered)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("entries", juce::var(entries));
        o->setProperty("deleted", deleted.getDynamicObject() != nullptr ? deleted : juce::var(new juce::DynamicObject()));
        o->setProperty("ordered", ordered);
        return juce::var(o);
    }

    // An entry's id; one from before there were ids gets it from what it holds (the same on every computer).
    inline juce::String idOf(const juce::var& entry)
    {
        const auto id = entry.getProperty("id", {}).toString();
        return id.isNotEmpty() ? id
                               : "old-" + juce::String::toHexString((entry.getProperty("name", {}).toString()
                                              + juce::JSON::toString(entry.getProperty("melody", {}), true)).hashCode64());
    }

    inline juce::int64 changedAt(const juce::var& entry) { return (juce::int64) entry.getProperty("changed", 0); }

    // The document after the lists here were edited: `list` is what is shown now (entries without "changed"), `removed`
    // the ids the user deleted. Only those count as removed: an entry that is merely not in the list (another window added
    // it, or a newer version wrote it) stays. What an entry holds besides name and category is kept as it was, except the
    // melody itself of the ids in `rewritten`.
    inline juce::var edited(const juce::var& doc, const juce::Array<juce::var>& list, const juce::StringArray& removed, juce::int64 now,
                            const juce::StringArray& rewritten = {})
    {
        auto* deleted = new juce::DynamicObject();
        const juce::var deletedVar(deleted);
        if (auto* d = doc.getProperty("deleted", {}).getDynamicObject())
            for (const auto& p : d->getProperties())
                deleted->setProperty(p.name, p.value);
        juce::Array<juce::var> old;
        if (auto* a = doc.getProperty("entries", {}).getArray())
            old = *a;

        juce::Array<juce::var> entries;
        juce::StringArray kept, before;
        for (const auto& e : list)
        {
            const auto id = idOf(e);
            const juce::var* was = nullptr;
            for (const auto& o : old)
                if (was == nullptr && idOf(o) == id)
                    was = &o;
            if (was == nullptr && deleted->hasProperty(id))
                continue;   // removed elsewhere meanwhile
            auto* n = new juce::DynamicObject();
            const juce::var entry(n);
            if (auto* o = (was != nullptr ? *was : e).getDynamicObject())
                for (const auto& p : o->getProperties())
                    n->setProperty(p.name, p.value);
            n->setProperty("id", id);
            n->setProperty("name", e.getProperty("name", {}));
            const auto category = e.getProperty("category", {}).toString();
            if (category.isNotEmpty())
                n->setProperty("category", category);
            else
                n->removeProperty("category");
            const bool anew = rewritten.contains(id);
            if (anew)
                n->setProperty("melody", e.getProperty("melody", {}));
            const bool unchanged = was != nullptr && ! anew && was->getProperty("name", {}).toString() == e.getProperty("name", {}).toString()
                                   && was->getProperty("category", {}).toString() == category;
            n->setProperty("changed", unchanged ? changedAt(*was) : now);
            entries.add(entry);
            kept.add(id);
        }
        for (const auto& o : old)
        {
            const auto id = idOf(o);
            if (kept.contains(id))
                before.add(id);
            else if (removed.contains(id))
                deleted->setProperty(id, now);
            else
                entries.add(o);
        }
        auto after = kept;
        for (int i = after.size(); --i >= 0;)
            if (! before.contains(after[i]))
                after.remove(i);
        return document(entries, deletedVar, after == before ? (juce::int64) doc.getProperty("ordered", 0) : now);
    }

    // Everything of both, minus what was removed. Of an entry on both sides the later change counts, and the order is
    // that of the side that was sorted last; what only the other side has goes in front (the newest come first).
    inline juce::var merge(const juce::var& mine, const juce::var& theirs)
    {
        auto* deleted = new juce::DynamicObject();
        const juce::var deletedVar(deleted);
        for (const auto* side : { &theirs, &mine })
            if (auto* d = side->getProperty("deleted", {}).getDynamicObject())
                for (const auto& p : d->getProperties())
                    if (! deleted->hasProperty(p.name) || (juce::int64) p.value > (juce::int64) deleted->getProperty(p.name))
                        deleted->setProperty(p.name, p.value);

        const auto ordered = [](const juce::var& d) { return (juce::int64) d.getProperty("ordered", 0); };
        const bool mineFirst = ordered(mine) > ordered(theirs);
        const auto& base = mineFirst ? mine : theirs;
        const auto& other = mineFirst ? theirs : mine;

        juce::StringArray ids, added;
        juce::HashMap<juce::String, juce::var> best;
        const auto take = [&](const juce::var& doc, juce::StringArray& order)
        {
            if (auto* list = doc.getProperty("entries", {}).getArray())
                for (const auto& e : *list)
                {
                    const auto id = idOf(e);
                    if (! best.contains(id))
                    {
                        best.set(id, e);
                        order.add(id);
                    }
                    else if (changedAt(e) > changedAt(best[id]))
                        best.set(id, e);
                }
        };
        take(base, ids);
        take(other, added);
        added.addArray(ids);

        juce::Array<juce::var> entries;
        for (const auto& id : added)
        {
            const auto e = best[id];
            if (! deleted->hasProperty(id) || changedAt(e) > (juce::int64) deleted->getProperty(id))
                entries.add(e);
        }
        return document(entries, deletedVar, juce::jmax(ordered(mine), ordered(theirs)));
    }

    inline bool same(const juce::var& a, const juce::var& b) { return juce::JSON::toString(a, true) == juce::JSON::toString(b, true); }

    struct Result
    {
        Cloud::Reply reply;   // of the request that failed, or of the last one
        juce::var doc;        // what the cloud holds now (only when the reply is ok)
    };

    // Blocking: brings the cloud up to date with `mine` and returns the merged document.
    inline Result run(const Cloud::Session& session, const juce::var& mine)
    {
        Result out;
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            out.reply = Cloud::call(session, "GET", "melodies");
            if (! out.reply.ok())
                return out;
            const int rev = (int) out.reply.body.getProperty("rev", 0);
            const auto data = out.reply.body.getProperty("data", {}).toString();
            const auto theirs = juce::JSON::parse(data);
            if (data.isNotEmpty() && theirs.getDynamicObject() == nullptr)
            {
                out.reply.status = 502;   // (something there that cannot be read is never written over)
                return out;
            }
            out.doc = merge(mine, theirs);
            if (same(out.doc, theirs) || (rev == 0 && out.doc.getProperty("entries", {}).size() == 0
                                          && out.doc.getProperty("deleted", {}).getDynamicObject()->getProperties().size() == 0))
                return out;
            auto* body = new juce::DynamicObject();
            body->setProperty("data", juce::JSON::toString(out.doc, true));
            body->setProperty("base", rev);
            out.reply = Cloud::call(session, "PUT", "melodies", juce::var(body));
            if (out.reply.status != 412)   // (else another computer was quicker: merge with that)
                return out;
        }
        return out;
    }
}
