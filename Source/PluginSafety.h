#pragma once

// Keeps third-party plugin code from taking Loopcake down:
//  - scanning loads each plugin in a helper process (Loopcake itself, started with a scan argument), and
//  - a licensing component that crashes on a background thread of its own only loses that thread.

#include <memory>
#include <juce_audio_processors/juce_audio_processors.h>

namespace PluginSafety
{
    std::unique_ptr<juce::KnownPluginList::CustomScanner> makeScanner();

    // True if this process was started as the scan helper; then it has done its work and ends here.
    bool runScanHelper(const juce::StringArray& args);

    void installCrashGuard();   // message thread, once at start-up
}
