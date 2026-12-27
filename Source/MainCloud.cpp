// Cloud storage: signing in, saving the project to the cloud and opening one from there (server/cloud.mjs).
#include "MainComponent.h"
#include "MainCommon.h"

namespace
{
juce::File cloudFile() { return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/cloud.json"); }

juce::File linksFile() { return cloudFile().getSiblingFile("cloud-links.json"); }   // project file -> cloud project

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& f : fields)
        o->setProperty(f.first, f.second);
    return juce::var(o);
}

void cloudMessage(const juce::String& title, const juce::String& text, bool warning = true)
{
    juce::AlertWindow::showMessageBoxAsync(warning ? juce::MessageBoxIconType::WarningIcon : juce::MessageBoxIconType::InfoIcon, title, text);
}

// One request on a background thread. The window blocks the app meanwhile, so the project cannot change under it.
struct CloudTask : juce::ThreadWithProgressWindow
{
    CloudTask(const juce::String& label, std::function<Cloud::Reply()> w, std::function<void(const Cloud::Reply&)> d)
        : juce::ThreadWithProgressWindow(label, false, false), work(std::move(w)), done(std::move(d)) {}
    void run() override { setProgress(-1.0); reply = work(); }
    void threadComplete(bool) override
    {
        const auto then = std::move(done);
        const auto r = reply;
        delete this;
        then(r);
    }
    std::function<Cloud::Reply()> work;
    std::function<void(const Cloud::Reply&)> done;
    Cloud::Reply reply;
};

// The list of cloud projects, or of the earlier versions of one.
class CloudList : public juce::Component, private juce::ListBoxModel
{
public:
    struct Row { juce::String id, name; int rev = 0, latest = 0; juce::String text; };

    std::function<void(Row)> onOpen, onVersions, onDelete;
    std::function<void()> onBack;

    CloudList()
    {
        list.setModel(this);
        list.setRowHeight(26);
        list.setColour(juce::ListBox::backgroundColourId, findColour(juce::ResizableWindow::backgroundColourId).darker(0.2f));
        addAndMakeVisible(list);
        for (auto* b : { &open, &versions, &remove, &back })
            addAndMakeVisible(b);
        open.onClick = [this] { if (const auto* r = selected()) onOpen(*r); };
        versions.onClick = [this] { if (const auto* r = selected()) onVersions(*r); };
        remove.onClick = [this] { if (const auto* r = selected()) onDelete(*r); };
        back.onClick = [this] { onBack(); };
        setSize(520, 360);
    }

    void show(std::vector<Row> r, bool earlierVersions)
    {
        rows = std::move(r);
        versions.setVisible(!earlierVersions);
        remove.setVisible(!earlierVersions);
        back.setVisible(earlierVersions);
        list.updateContent();
        list.selectRow(0);
        list.repaint();
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(10);
        auto buttons = area.removeFromBottom(30);
        area.removeFromBottom(8);
        list.setBounds(area);
        open.setBounds(buttons.removeFromRight(100));
        buttons.removeFromRight(8);
        versions.setBounds(buttons.removeFromRight(100));
        back.setBounds(buttons.removeFromLeft(100));
        remove.setBounds(versions.getX() - 108, buttons.getY(), 100, buttons.getHeight());
    }

private:
    const Row* selected() const
    {
        const int i = list.getSelectedRow();
        return i >= 0 && i < (int) rows.size() ? &rows[(size_t) i] : nullptr;
    }
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem(int i, juce::Graphics& g, int w, int h, bool isSelected) override
    {
        if (i < 0 || i >= (int) rows.size())
            return;
        if (isSelected)
            g.fillAll(findColour(juce::TextEditor::highlightColourId));
        g.setColour(findColour(juce::Label::textColourId));
        g.drawText(rows[(size_t) i].text, 8, 0, w - 16, h, juce::Justification::centredLeft);
    }
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { open.triggerClick(); }
    void returnKeyPressed(int) override { open.triggerClick(); }

    std::vector<Row> rows;
    juce::ListBox list;
    juce::TextButton open { "Open" }, versions { "Versions" }, remove { "Delete..." }, back { "Back" };
};

juce::String when(const juce::var& modified)
{
    const juce::Time t = modified.isString() ? juce::Time::fromISO8601(modified.toString()) : juce::Time((juce::int64) modified);
    return t.toMilliseconds() > 0 ? t.formatted("%d.%m.%Y %H:%M") : juce::String();
}
}

juce::String MainComponent::cloudServer() { return Cloud::load(cloudFile()).server; }

void MainComponent::selectCloudServer(const juce::String& server) { Cloud::select(cloudFile(), server); }

juce::String MainComponent::cloudLegacyServer() { return Cloud::legacyServer(cloudFile()); }

void MainComponent::cloudRequest(const juce::String& server, const juce::String& label, const juce::String& method, const juce::String& path, const juce::var& body,
                                 std::function<void(const Cloud::Reply&)> then)
{
    const auto session = Cloud::load(cloudFile(), server);
    juce::Component::SafePointer<MainComponent> safe(this);
    (new CloudTask(label, [session, method, path, body] { return Cloud::call(session, method, path, body); },
                   [safe, then, session](const Cloud::Reply& r)
                   {
                       if (safe == nullptr)
                           return;
                       if (r.status == 401 && session.token.isNotEmpty())   // the sign-in ran out
                           Cloud::store(cloudFile(), { session.server, session.user, {} });
                       then(r);
                   }))->launchThread();
}

// Asks for name and password; `then` runs once signed in.
void MainComponent::cloudSignIn(const juce::String& server, std::function<void()> then, const juce::String& error)
{
    const auto s = Cloud::load(cloudFile(), server);
    const auto text = error.isNotEmpty() ? error : juce::String("Accounts are by invitation: set your password with the invitation link first.\n" + s.server);
    auto* w = new juce::AlertWindow("Sign in to the cloud (" + Cloud::serverName(s.server) + ")", text,
                                    juce::MessageBoxIconType::NoIcon);
    w->addTextEditor("name", s.user, "Name");
    w->addTextEditor("password", {}, "Password", true);
    w->addButton("Sign in", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    FlatLook::compactAlert(*w, text, true);
    juce::Component::SafePointer<MainComponent> safe(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe, w, then, server = s.server](int result)
    {
        if (result != 1 || safe == nullptr)
            return;
        const auto name = w->getTextEditorContents("name").trim().toLowerCase();
        const auto password = w->getTextEditorContents("password");
        Cloud::store(cloudFile(), { server, name, {} });
        safe->cloudRequest(server, "Signing in...", "POST", "login", object({ { "user", name }, { "password", password }, { "device", "windows" } }),
                           [safe, then, server, name](const Cloud::Reply& r)
        {
            const auto token = r.body.getProperty("token", {}).toString();
            if (!r.ok() || token.isEmpty())
            {
                safe->cloudSignIn(server, then, r.error());
                return;
            }
            Cloud::store(cloudFile(), { server, r.body.getProperty("user", name).toString(), token });
            safe->syncMelodiesSoon();
            if (then)
                then();
        });
    }), true);
}

void MainComponent::cloudAccount()
{
    const auto server = cloudServer();
    if (Cloud::load(cloudFile(), server).token.isEmpty())
    {
        cloudSignIn(server, [this] { cloudAccount(); });
        return;
    }
    cloudRequest(server, "Reading your account...", "GET", "me", {}, [this, server](const Cloud::Reply& r)
    {
        if (r.status == 401) { cloudSignIn(server, [this] { cloudAccount(); }); return; }
        if (!r.ok())         { cloudMessage("Cloud account", r.error()); return; }
        const auto s = Cloud::load(cloudFile(), server);
        const auto mb = [](const juce::var& bytes) { return juce::String((double) bytes / (1024.0 * 1024.0), 1) + " MB"; };
        juce::Component::SafePointer<MainComponent> safe(this);
        juce::AlertWindow::showYesNoCancelBox(juce::MessageBoxIconType::InfoIcon, "Cloud account",
            "Signed in as " + s.user + " on " + Cloud::serverName(s.server) + "\n" + s.server + "\n" + mb(r.body.getProperty("used", 0)) + " of " + mb(r.body.getProperty("quota", 0)) + " used",
            "Sign out", "Open web app", "Close", this,
            juce::ModalCallbackFunction::create([safe, s](int result)
            {
                if (safe == nullptr)
                    return;
                if (result == 2)
                    juce::URL(s.server + "/app/").launchInDefaultBrowser();
                if (result == 1)
                    safe->cloudRequest(s.server, "Signing out...", "POST", "logout", object({}), [s](const Cloud::Reply&)
                    {
                        Cloud::store(cloudFile(), { s.server, s.user, {} });   // signed out here even if the server could not be told
                    });
            }));
    });
}

void MainComponent::storeCloudLink()
{
    writeCloudLink(currentFile, cloudLink);
}

// An empty link forgets the file's.
void MainComponent::writeCloudLink(const juce::File& file, const Cloud::Link& link)
{
    if (file == juce::File())
        return;
    auto all = juce::JSON::parse(linksFile());
    if (!all.isObject())
        all = object({});
    const juce::Identifier key(file.getFullPathName());
    if (link.id.isEmpty())
        all.getDynamicObject()->removeProperty(key);
    else
        all.getDynamicObject()->setProperty(key, object({ { "id", link.id }, { "rev", link.rev }, { "user", link.user }, { "server", link.server }, { "old", link.old } }));
    linksFile().getParentDirectory().createDirectory();
    linksFile().replaceWithText(juce::JSON::toString(all));
}

Cloud::Link MainComponent::cloudLinkOf(const juce::File& f)
{
    const auto v = juce::JSON::parse(linksFile()).getProperty(juce::Identifier(f.getFullPathName()), {});
    return { v.getProperty("id", {}).toString(), (int) v.getProperty("rev", 0), v.getProperty("user", {}).toString(),
             v.getProperty("server", cloudLegacyServer()).toString(), (bool) v.getProperty("old", false) };
}

void MainComponent::cloudSave(bool quiet, std::function<void()> then)
{
    // Ctrl+S stays with the server the project is stored on; "Save as > In cloud" goes to the selected one.
    const auto s = Cloud::load(cloudFile(), quiet && cloudLink.id.isNotEmpty() ? cloudLink.server : juce::String());
    if (s.token.isEmpty())
    {
        cloudSignIn(s.server, [this, quiet, then] { cloudSave(quiet, then); });
        return;
    }
    const bool known = cloudLink.id.isNotEmpty() && cloudLink.user == s.user && cloudLink.server == s.server;
    cloudSend(s.server, known ? cloudLink.rev : 0, quiet, then);
}

// base = the version this one replaces; 0 = store it as a new project.
void MainComponent::cloudSend(const juce::String& server, int base, bool quiet, std::function<void()> then)
{
    if (*autoSaveRunning)   // let the auto-save finish first: it moves the version on
    {
        const int before = cloudLink.rev;
        afterAutoSave([this, server, base, before, quiet, then]
        {
            cloudSend(server, base > 0 && base == before ? cloudLink.rev : base, quiet, then);
        });
        return;
    }
    captureVstStates();
    const auto name = baseName();
    const auto data = ProjectFile::toJson(song);
    const auto body = base > 0 ? object({ { "name", name }, { "data", data }, { "base", base } })
                               : object({ { "name", name }, { "data", data } });
    cloudRequest(server, "Saving to the cloud (" + Cloud::serverName(server) + ")...", base > 0 ? "PUT" : "POST", base > 0 ? "projects/" + cloudLink.id : juce::String("projects"), body,
                 [this, server, base, name, quiet, then](const Cloud::Reply& r)
    {
        if (r.status == 401) { cloudSignIn(server, [this, quiet, then] { cloudSave(quiet, then); }); return; }
        if (r.status == 404 && base > 0) { cloudSend(server, 0, quiet, then); return; }   // deleted meanwhile: it becomes a new one
        if (r.status == 412)
        {
            const int theirs = (int) r.body.getProperty("rev", 0);
            juce::Component::SafePointer<MainComponent> safe(this);
            juce::AlertWindow::showYesNoCancelBox(juce::MessageBoxIconType::QuestionIcon, "Changed in the cloud",
                "\"" + name + "\" was saved from somewhere else since you opened it.",
                "Overwrite it", "Save as a new project", "Cancel", this,
                juce::ModalCallbackFunction::create([safe, server, theirs, quiet, then](int result)
                {
                    if (safe != nullptr && result == 1)      safe->cloudSend(server, theirs, quiet, then);
                    else if (safe != nullptr && result == 2) safe->cloudSend(server, 0, quiet, then);
                }));
            return;
        }
        if (!r.ok()) { cloudMessage("Not saved to the cloud", r.error()); return; }
        cloudLink = { r.body.getProperty("id", {}).toString(), (int) r.body.getProperty("rev", 0), Cloud::load(cloudFile(), server).user, server };
        storeCloudLink();
        cloudSync.behind = cloudSync.paused = false;
        cloudSync.sentAt = juce::Time::getMillisecondCounter();
        if (currentFile == juce::File())
            dirty = false;   // with a file on this computer, that one still has to be saved
        refreshProjectTabs();
        saveSession(true);
        if (then)
            then();
        else if (!quiet)
            cloudMessage("Saved to the cloud", "\"" + name + "\" is stored in your cloud (" + Cloud::serverName(server) + ").", false);
    });
}

void MainComponent::afterAutoSave(std::function<void()> then)
{
    if (!*autoSaveRunning)
    {
        then();
        return;
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    (new CloudTask("Finishing the auto-save...",
                   [running = autoSaveRunning] { while (*running) juce::Thread::sleep(50); return Cloud::Reply(); },
                   [safe, then](const Cloud::Reply&) { if (safe != nullptr) then(); }))->launchThread();
}

// Called from the timer. At most every 5 minutes per project (the server keeps only the last 10 versions), only while
// nothing plays or records and the last edit is a few seconds old. Never asks anything: what needs a decision or a sign-in
// is left for Ctrl+S.
void MainComponent::autoSaveToCloud()
{
    constexpr juce::uint32 idleMs = 10000, spacingMs = 5 * 60 * 1000;
    const auto id = cloudLink.id;
    if (!cloudAutoSave || *autoSaveRunning || id.isEmpty() || cloudLink.old || !cloudSync.behind || cloudSync.paused)
        return;
    if (sequencer.isPlaying() || tracksLocked() || juce::Component::getCurrentlyModalComponent() != nullptr)
        return;
    const auto now = juce::Time::getMillisecondCounter();
    if (now - lastEditMs < idleMs || (cloudSync.sentAt != 0 && now - cloudSync.sentAt < spacingMs))
        return;
    const auto session = Cloud::load(cloudFile(), cloudLink.server);
    if (session.token.isEmpty() || session.user != cloudLink.user || session.server != cloudLink.server)
    {
        cloudSync.paused = true;
        sayStatus("Cloud auto-save is off for this project until you sign in: press Ctrl+S.");
        return;
    }

    captureVstStates();
    const auto data = ProjectFile::toJson(song);
    const auto body = object({ { "name", baseName() }, { "data", data }, { "base", cloudLink.rev } });
    const auto edits = cloudSync.edits;
    const int key = activeProjectKey();
    *autoSaveRunning = true;
    cloudSync.sentAt = now;
    juce::Component::SafePointer<MainComponent> safe(this);
    juce::Thread::launch([safe, running = autoSaveRunning, session, id, data, body, edits, key]
    {
        const auto r = Cloud::call(session, "PUT", "projects/" + id, body);
        juce::MessageManager::callAsync([safe, running, session, id, data, edits, key, r]
        {
            *running = false;
            if (safe == nullptr)
                return;
            auto& o = *safe;
            if (r.status == 401)
                Cloud::store(cloudFile(), { session.server, session.user, {} });

            // The tab it was sent from: it may not be the one on screen any more.
            OpenProject* parked = nullptr;
            const bool live = o.activeProjectKey() == key;
            if (!live)
                for (auto& p : o.projects)
                    if (p.key == key)
                        parked = &p;
            if (!live && parked == nullptr)
                return;
            auto& link = live ? o.cloudLink : parked->cloud;
            auto& sync = live ? o.cloudSync : parked->sync;
            auto& isDirty = live ? o.dirty : parked->dirty;
            const auto file = live ? o.currentFile : parked->file;
            if (link.id != id)
                return;   // "Save as" made it another project meanwhile

            if (r.status == 401 || r.status == 412 || r.status == 404)
            {
                sync.paused = true;
                o.sayStatus(r.status == 401 ? "Cloud auto-save: the sign-in ran out. Press Ctrl+S to sign in."
                                            : "Not auto-saved: the project was changed or deleted in the cloud. Press Ctrl+S to decide.");
                return;
            }
            if (!r.ok())
            {
                o.sayStatus("Cloud auto-save failed (" + r.error() + "). It will try again in 5 minutes.");
                return;
            }
            link.rev = (int) r.body.getProperty("rev", 0);
            const bool unchanged = sync.edits == edits;
            sync.behind = !unchanged;
            // The file on this computer gets what was uploaded, unless it was saved by hand meanwhile (it is newer then).
            bool written = file == juce::File() || !isDirty;
            if (!written)
            {
                written = file.replaceWithText(data);
                if (written && live)
                    o.rememberProject(file);
            }
            if (written)
            {
                writeCloudLink(file, link);   // (else the file keeps the old version number: it does not hold this one)
                if (unchanged)
                    isDirty = false;
            }
            o.refreshProjectTabs();
            o.saveSession(true);
            o.sayStatus(written ? "Auto-saved to the cloud." : "Auto-saved to the cloud, but the file on this computer could not be written.");
        });
    });
}

void MainComponent::cloudOpen()
{
    const auto server = cloudServer();
    if (Cloud::load(cloudFile(), server).token.isEmpty())
    {
        cloudSignIn(server, [this] { cloudOpen(); });
        return;
    }
    cloudRequest(server, "Reading your projects...", "GET", "projects", {}, [this, server](const Cloud::Reply& r)
    {
        if (r.status == 401) { cloudSignIn(server, [this] { cloudOpen(); }); return; }
        if (!r.ok())         { cloudMessage("Cloud", r.error()); return; }
        std::vector<CloudList::Row> rows;
        if (const auto* list = r.body.getProperty("projects", {}).getArray())
            for (const auto& p : *list)
            {
                const auto name = p.getProperty("name", {}).toString();
                const int rev = (int) p.getProperty("rev", 0);
                rows.push_back({ p.getProperty("id", {}).toString(), name, rev, rev, name + "    " + when(p.getProperty("modified", {})) });
            }
        if (rows.empty())
        {
            cloudMessage("Cloud", "There are no projects in your cloud (" + Cloud::serverName(server) + ") yet.", false);
            return;
        }

        auto* content = new CloudList();
        juce::Component::SafePointer<MainComponent> safe(this);
        juce::Component::SafePointer<CloudList> view(content);
        const auto closeDialog = [view]
        {
            if (view != nullptr)
                if (auto* d = view->findParentComponentOfClass<juce::DialogWindow>())
                    d->exitModalState(0);
        };
        content->onOpen = [safe, server, closeDialog](CloudList::Row row)
        {
            closeDialog();
            if (safe != nullptr)
                safe->cloudLoad(server, row.id, row.rev, row.latest);
        };
        content->onBack = [safe, closeDialog]
        {
            closeDialog();
            if (safe != nullptr)
                safe->cloudOpen();
        };
        content->onVersions = [safe, server, view](CloudList::Row row)
        {
            if (safe == nullptr)
                return;
            safe->cloudRequest(server, "Reading the versions...", "GET", "projects/" + row.id + "/versions", {}, [view, row](const Cloud::Reply& v)
            {
                if (view == nullptr)
                    return;
                if (!v.ok()) { cloudMessage("Cloud", v.error()); return; }
                std::vector<CloudList::Row> versions;
                if (const auto* list = v.body.getProperty("versions", {}).getArray())
                    for (const auto& item : *list)
                    {
                        const int rev = (int) item.getProperty("rev", 0);
                        versions.push_back({ row.id, row.name, rev, row.latest,
                                             row.name + "    version " + juce::String(rev) + "    " + when(item.getProperty("modified", {})) });
                    }
                std::sort(versions.begin(), versions.end(), [](const auto& a, const auto& b) { return a.rev > b.rev; });
                view->show(std::move(versions), true);
            });
        };
        content->onDelete = [safe, server, closeDialog](CloudList::Row row)
        {
            juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, "Delete from the cloud",
                "Delete \"" + row.name + "\" and its earlier versions from the cloud? This cannot be undone.", "Delete", "Cancel", nullptr,
                juce::ModalCallbackFunction::create([safe, server, closeDialog, row](int result)
                {
                    if (result != 1 || safe == nullptr)
                        return;
                    safe->cloudRequest(server, "Deleting...", "DELETE", "projects/" + row.id, {}, [safe, closeDialog](const Cloud::Reply& d)
                    {
                        closeDialog();
                        if (!d.ok()) cloudMessage("Cloud", d.error());
                        else         safe->cloudOpen();
                    });
                }));
        };
        content->show(std::move(rows), false);

        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned(content);
        o.dialogTitle = "Open from the cloud (" + Cloud::serverName(server) + ")";
        o.dialogBackgroundColour = getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId);
        o.componentToCentreAround = this;
        o.useNativeTitleBar = true;
        o.resizable = false;
        o.launchAsync();
    });
}

// Opens version `rev` in a new tab. `latest` is what a later save replaces, also when an earlier version was opened.
void MainComponent::cloudLoad(const juce::String& server, const juce::String& id, int rev, int latest)
{
    const auto path = "projects/" + id + (rev == latest ? juce::String() : "/versions/" + juce::String(rev));
    cloudRequest(server, "Opening...", "GET", path, {}, [this, server, id, rev, latest](const Cloud::Reply& r)
    {
        if (r.status == 401) { cloudSignIn(server, [this] { cloudOpen(); }); return; }
        if (!r.ok())         { cloudMessage("Cannot open project", r.error()); return; }
        const auto data = r.body.getProperty("data", {});
        Song s;
        if (!ProjectFile::fromJson(data.isString() ? data.toString() : juce::JSON::toString(data), s))
        {
            cloudMessage("Cannot open project", "That is not a valid project file.");
            return;
        }
        addProject(std::move(s), juce::File(), false);
        projectName = juce::File::createLegalFileName(r.body.getProperty("name", "Untitled").toString()).trim();
        cloudLink = { id, latest, Cloud::load(cloudFile(), server).user, server, rev != latest };
        applyView(rememberedView(currentFile, cloudLink));   // as it was left the last time
        refreshProjectTabs();
        saveSession(true);
        if (cloudLink.old)
            sayStatus("Earlier version opened: auto-save is off until you save it.");
    });
}

void MainComponent::syncMelodiesSoon(int ms)
{
    melodySyncAt = juce::jmin(melodySyncAt, juce::Time::currentTimeMillis() + ms);
}

// In the background and without questions. Without a sign-in, or when the server cannot be reached, the melodies stay
// on this computer and the next try passes on what changed.
void MainComponent::syncMelodies()
{
    const auto now = juce::Time::currentTimeMillis();
    if (now < melodySyncAt || *melodySyncRunning)
        return;
    melodySyncAt = now + (melodiesOpen ? 60000 : 600000);   // (for what other computers change)
    const auto session = Cloud::load(cloudFile(), cloudServer());
    juce::var mine;
    if (session.token.isEmpty() || !Melodies::readDocument(mine))
        return;
    *melodySyncRunning = true;
    juce::Component::SafePointer<MainComponent> safe(this);
    juce::Thread::launch([safe, running = melodySyncRunning, session, mine = juce::JSON::toString(mine, true)]
    {
        const auto result = MelodySync::run(session, juce::JSON::parse(mine));
        juce::MessageManager::callAsync([safe, running, session, mine, result]
        {
            *running = false;
            if (safe == nullptr)
                return;
            auto& o = *safe;
            if (!result.reply.ok())
            {
                if (result.reply.status == 401)
                    Cloud::store(cloudFile(), { session.server, session.user, {} });
                if (!o.melodySyncWarned && o.melodiesOpen)
                {
                    o.melodySyncWarned = true;
                    o.sayStatus(result.reply.status == 404 ? juce::String("Melodies stay on this computer: the cloud server does not store them yet.")
                                                           : "Melodies not synced with the cloud: " + result.reply.error());
                }
                return;
            }
            o.melodySyncWarned = false;
            juce::var local;
            if (!Melodies::readDocument(local))
                return;
            if (juce::JSON::toString(local, true) != mine)
                o.syncMelodiesSoon(2000);   // changed here meanwhile: that goes up next
            const auto merged = MelodySync::merge(local, result.doc);
            if (MelodySync::same(merged, local))
                return;
            // Not under an open dialog, menu or drag: they refer to the cards by their place.
            if (juce::Component::getCurrentlyModalComponent() != nullptr || o.recorderOpen.load()
                || juce::ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown())
            {
                o.syncMelodiesSoon(3000);
                return;
            }
            const bool visibleChange = !MelodySync::same(merged.getProperty("entries", {}), local.getProperty("entries", {}));
            if (!Melodies::writeDocument(merged) || !visibleChange)
                return;
            o.reloadMelodies();
            o.melodyPanel.refresh(o.melodiesRight, o.song.barBeats());
            o.sayStatus("Melodies updated from the cloud.");
        });
    });
}
