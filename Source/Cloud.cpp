#include "Cloud.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <wincrypt.h>
#endif

namespace Cloud
{

// Windows data protection: only this Windows user can read the token back. Elsewhere it is not kept at all.
static juce::String protect(const juce::String& text)
{
   #if JUCE_WINDOWS
    DATA_BLOB in { (DWORD) text.getNumBytesAsUTF8(), (BYTE*) text.toRawUTF8() }, out {};
    if (text.isNotEmpty() && CryptProtectData(&in, L"Loopcake", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
    {
        const auto s = juce::Base64::toBase64(out.pbData, out.cbData);
        LocalFree(out.pbData);
        return s;
    }
   #else
    juce::ignoreUnused(text);
   #endif
    return {};
}

static juce::String unprotect(const juce::String& base64)
{
   #if JUCE_WINDOWS
    juce::MemoryOutputStream bytes;
    if (base64.isNotEmpty() && juce::Base64::convertFromBase64(bytes, base64))
    {
        DATA_BLOB in { (DWORD) bytes.getDataSize(), (BYTE*) bytes.getData() }, out {};
        if (CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        {
            const auto s = juce::String::fromUTF8((const char*) out.pbData, (int) out.cbData);
            LocalFree(out.pbData);
            return s;
        }
    }
   #else
    juce::ignoreUnused(base64);
   #endif
    return {};
}

juce::String Reply::error() const
{
    if (status == 0)
        return "The cloud cannot be reached.";
    const auto text = body.getProperty("error", {}).toString();
    return text.isNotEmpty() ? text : "The server refused that (" + juce::String(status) + ").";
}

juce::String defaultServer() { return "https://loopcake.stackframeapps.com"; }

juce::String cleanServer(juce::String a)
{
    a = a.trim();
    if (a.isEmpty())
        return defaultServer();
    if (!a.contains("://"))
        a = "https://" + a;
    while (a.endsWithChar('/'))
        a = a.dropLastCharacters(1);
    if (a.startsWithIgnoreCase("https://"))
        return a;
    const auto host = a.fromFirstOccurrenceOf("://", false, false).upToFirstOccurrenceOf("/", false, false).upToFirstOccurrenceOf(":", false, false);
    // ('@' would make what stands before it a user name, not the computer connected to)
    return a.startsWithIgnoreCase("http://") && !a.containsChar('@') && (host == "127.0.0.1" || host == "localhost") ? a : juce::String();
}

Session load(const juce::File& file)
{
    const auto v = juce::JSON::parse(file);
    Session s;
    s.server = cleanServer(v.getProperty("server", {}).toString());
    if (s.server.isEmpty())
        return { defaultServer(), {}, {} };
    s.user = v.getProperty("user", {}).toString();
    s.token = unprotect(v.getProperty("token", {}).toString());
    return s;
}

void store(const juce::File& file, const Session& s)
{
    auto* o = new juce::DynamicObject();
    o->setProperty("server", s.server);
    o->setProperty("user", s.user);
    o->setProperty("token", protect(s.token));
    file.getParentDirectory().createDirectory();
    file.replaceWithText(juce::JSON::toString(juce::var(o)));
}

Reply call(const Session& s, const juce::String& method, const juce::String& path, const juce::var& body)
{
    juce::URL url(s.server + "/api/" + path);
    juce::String headers;
    if (!body.isVoid())
    {
        url = url.withPOSTData(juce::JSON::toString(body, true));
        headers << "Content-Type: application/json\r\n";
    }
    if (s.token.isNotEmpty())
        headers << "Authorization: Bearer " << s.token << "\r\n";

    Reply reply;
    int status = 0;
    const auto stream = url.createInputStream(juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                                                  .withHttpRequestCmd(method)
                                                  .withExtraHeaders(headers)
                                                  .withStatusCode(&status)
                                                  .withNumRedirectsToFollow(0)
                                                  .withConnectionTimeoutMs(20000));
    if (stream == nullptr)
        return reply;
    reply.body = juce::JSON::parse(stream->readEntireStreamAsString());
    // A page that is not the service (no JSON) counts as a refusal, never as success.
    reply.status = reply.body.isObject() ? status : (status >= 200 && status < 300 ? 502 : status);
    return reply;
}

}
