#include "PluginSafety.h"

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace
{
    const char* const scanArgument = "--scan-plugin";

    class OutOfProcessScanner : public juce::KnownPluginList::CustomScanner
    {
    public:
        bool findPluginTypesFor(juce::AudioPluginFormat&, juce::OwnedArray<juce::PluginDescription>& result, const juce::String& file) override
        {
            for (int attempt = 0; attempt < 2; ++attempt)   // (some plugins fail now and then)
            {
                const juce::TemporaryFile out(".xml");
                juce::ChildProcess helper;
                const auto exe = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
                if (!helper.start(juce::StringArray { exe, scanArgument, file, out.getFile().getFullPathName() }, 0))
                    return false;
                const auto started = juce::Time::getMillisecondCounter();
                while (helper.isRunning() && juce::Time::getMillisecondCounter() - started < 90000)
                {
                    if (shouldExit())
                    {
                        helper.kill();
                        return true;   // Loopcake is closing: not the plugin's fault, so don't blacklist it
                    }
                    juce::Thread::sleep(30);
                }
                if (helper.isRunning())
                    helper.kill();
                if (auto xml = juce::XmlDocument::parse(out.getFile()))
                {
                    for (auto* e : xml->getChildIterator())
                        if (auto d = std::make_unique<juce::PluginDescription>(); d->loadFromXml(*e))
                            result.add(d.release());
                    return true;
                }
            }
            return false;   // crashed or hung: blacklisted until a full rescan
        }
    };

   #if JUCE_WINDOWS
    DWORD messageThread = 0;
    LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;

    LONG WINAPI guard(EXCEPTION_POINTERS* info)
    {
        HMODULE module = nullptr;
        wchar_t path[MAX_PATH] {};
        if (GetCurrentThreadId() != messageThread
            && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                  (LPCWSTR) info->ExceptionRecord->ExceptionAddress, &module)
            && GetModuleFileNameW(module, path, MAX_PATH - 1) != 0
            && wcsstr(path, L"license-engine-access") != nullptr)
            Sleep(INFINITE);   // park the broken thread; everything else carries on
        return previousFilter != nullptr ? previousFilter(info) : EXCEPTION_CONTINUE_SEARCH;
    }
   #endif
}

std::unique_ptr<juce::KnownPluginList::CustomScanner> PluginSafety::makeScanner()
{
    return std::make_unique<OutOfProcessScanner>();
}

bool PluginSafety::runScanHelper(const juce::StringArray& args)
{
    if (args.size() < 3 || args[0].unquoted() != scanArgument)
        return false;
   #if JUCE_WINDOWS
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);   // a crashing plugin must not leave a dialog behind
   #endif
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile(found, args[1].unquoted());
    juce::XmlElement xml("PLUGINS");
    for (auto* d : found)
        xml.addChildElement(d->createXml().release());
    xml.writeTo(juce::File(args[2].unquoted()));
   #if JUCE_WINDOWS
    TerminateProcess(GetCurrentProcess(), 0);   // no unloading: what the plugin left running ends with the process
   #endif
    return true;
}

void PluginSafety::installCrashGuard()
{
   #if JUCE_WINDOWS
    messageThread = GetCurrentThreadId();
    previousFilter = SetUnhandledExceptionFilter(guard);
   #endif
}
