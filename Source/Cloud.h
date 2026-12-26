// Client of the cloud service (server/cloud.mjs): the sign-in kept on this computer, and the HTTP requests.
#pragma once
#include <juce_core/juce_core.h>

namespace Cloud
{
    // Where a project is stored in the cloud: the one it was opened from or last saved to.
    struct Link
    {
        juce::String id;
        int rev = 0;
        juce::String user;
        juce::String server;
        bool old = false;   // an earlier version was opened: no auto-save over the latest one until it is saved by hand
    };

    struct Session
    {
        juce::String server, user, token;   // token empty = not signed in
    };

    struct Reply
    {
        int status = 0;   // 0 = the server could not be reached
        juce::var body;
        bool ok() const { return status >= 200 && status < 300; }
        juce::String error() const;
    };

    juce::String defaultServer();   // LIVE
    juce::String qaServer();
    juce::String serverName(const juce::String& server);   // "LIVE", "QA", or the address of another one
    // "example.com/x/" -> "https://example.com/x"; empty when it is not usable (plain http only to this computer).
    juce::String cleanServer(juce::String address);

    // The file keeps one sign-in per server, and which of them is selected.
    Session load(const juce::File& file, const juce::String& server = {});   // empty = the selected server
    void store(const juce::File& file, const Session& session);             // the token is encrypted for this Windows user
    void select(const juce::File& file, const juce::String& server);
    // The server of the first version's single sign-in: where links that name no server point to.
    juce::String legacyServer(const juce::File& file);

    // Blocking: call it from a background thread. `path` is below <server>/api/.
    Reply call(const Session& session, const juce::String& method, const juce::String& path, const juce::var& body = {});
}
