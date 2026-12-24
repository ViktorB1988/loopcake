// The Windows cloud client against a running service: CloudClientTest <server> <user> <password>
// (start one with `node server/cloud.mjs` on a throw-away LOOPCAKE_DATA and invite the user first).
#include "../Source/Cloud.h"
#include <iostream>

static int failures = 0;
static void check(bool ok, const char* what)
{
    if (!ok) { ++failures; std::cout << "FAIL: " << what << std::endl; }
}

static juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& f : fields)
        o->setProperty(f.first, f.second);
    return juce::var(o);
}

int main(int argc, char** argv)
{
    check(Cloud::cleanServer("example.com/x/") == "https://example.com/x", "https is assumed");
    check(Cloud::cleanServer("") == Cloud::defaultServer(), "empty = default server");
    check(Cloud::cleanServer("http://example.com").isEmpty(), "no plain http to another computer");
    check(Cloud::cleanServer("http://127.0.0.1.example.com").isEmpty(), "no plain http to a look-alike");
    check(Cloud::cleanServer("http://127.0.0.1:80@example.com").isEmpty(), "no plain http through a user name");
    check(Cloud::cleanServer("http://127.0.0.1:8790") == "http://127.0.0.1:8790", "plain http to this computer");

    const juce::TemporaryFile temp(".json");
    Cloud::store(temp.getFile(), { "https://example.com", "me", "secret-token" });
    check(!temp.getFile().loadFileAsString().contains("secret-token"), "token is not stored readable");
    check(Cloud::load(temp.getFile(), "https://example.com").token == "secret-token", "token comes back");
    check(Cloud::load(temp.getFile()).server == Cloud::defaultServer() && Cloud::load(temp.getFile()).token.isEmpty(), "LIVE is selected at first");
    Cloud::store(temp.getFile(), { Cloud::qaServer(), "tester", "qa-token" });
    Cloud::select(temp.getFile(), Cloud::qaServer());
    check(Cloud::load(temp.getFile()).token == "qa-token", "the selected server is used");
    check(Cloud::load(temp.getFile(), "https://example.com").token == "secret-token", "each server keeps its sign-in");

    // a file from the first version: one sign-in, without "accounts"
    Cloud::store(temp.getFile(), { "https://example.com", "me", "old-token" });
    auto saved = juce::JSON::parse(temp.getFile());
    auto account = saved.getProperty("accounts", {}).getProperty(juce::Identifier("https://example.com"), {});
    temp.getFile().replaceWithText(juce::JSON::toString(object({ { "server", "https://example.com" }, { "user", "me" }, { "token", account.getProperty("token", {}) } })));
    check(Cloud::load(temp.getFile()).token == "old-token", "the old file is still read");
    check(Cloud::legacyServer(temp.getFile()) == "https://example.com", "old links point to the old server");
    Cloud::select(temp.getFile(), Cloud::qaServer());
    check(Cloud::load(temp.getFile(), "https://example.com").token == "old-token", "and keeps its sign-in");
    check(Cloud::legacyServer(temp.getFile()) == "https://example.com", "also after switching");

    if (argc > 3)
    {
        Cloud::Session s { Cloud::cleanServer(argv[1]), argv[2], {} };
        const auto in = Cloud::call(s, "POST", "login", object({ { "user", s.user }, { "password", juce::String(argv[3]) }, { "device", "test" } }));
        check(in.ok(), "sign in");
        s.token = in.body.getProperty("token", {}).toString();
        const juce::String data = juce::String::fromUTF8("{\"tracks\":[],\"name\":\"K\xc3\xa4se\"}");

        const auto made = Cloud::call(s, "POST", "projects", object({ { "name", juce::String::fromUTF8("K\xc3\xa4se") }, { "data", data } }));
        check(made.ok(), "create");
        const auto path = "projects/" + made.body.getProperty("id", {}).toString();
        const int rev = (int) made.body.getProperty("rev", 0);
        check(Cloud::call(s, "PUT", path, object({ { "name", "two" }, { "data", data }, { "base", rev } })).ok(), "save again");
        const auto stale = Cloud::call(s, "PUT", path, object({ { "name", "two" }, { "data", data }, { "base", rev } }));
        check(stale.status == 412 && (int) stale.body.getProperty("rev", 0) == rev + 1, "stale save is refused");
        const auto old = Cloud::call(s, "GET", path + "/versions/" + juce::String(rev));
        check(old.ok() && old.body.getProperty("data", {}).toString() == data, "earlier version, non-ASCII intact");
        check(Cloud::call(s, "GET", "projects").body.getProperty("projects", {}).size() >= 1, "list");
        check(Cloud::call(s, "DELETE", path).ok(), "delete");
        check(Cloud::call(s, "GET", path).status == 404, "gone");
        check(Cloud::call(s, "POST", "logout", object({})).ok(), "sign out");
        const auto out = Cloud::call(s, "GET", "me");
        check(out.status == 401 && out.error().isNotEmpty(), "signed out");
        check(Cloud::call({ "http://127.0.0.1:1", {}, {} }, "GET", "ping").status == 0, "unreachable");
    }

    std::cout << (failures == 0 ? "cloud client ok" : "cloud client FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
