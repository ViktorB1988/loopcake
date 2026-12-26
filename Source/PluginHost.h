#pragma once

#include <functional>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

// Finds installed VST3 plugins (in the background, cached between runs) and creates instances of them.
class PluginHost : private juce::Thread
{
public:
    PluginHost();
    ~PluginHost() override;

    void startScan(bool full = false);                 // incremental by default; `full` forgets everything and probes every plugin again
    bool isScanning() const { return isThreadRunning(); }
    std::function<void()> onScanFinished;              // called on the message thread

    std::vector<juce::PluginDescription> instruments() const;   // the enabled ones, sorted by name
    std::vector<juce::PluginDescription> effects() const;
    std::vector<juce::PluginDescription> allOf(bool instrument) const;   // disabled ones included
    // Disabled plugins are not offered any more (find() still knows them: projects that use one keep playing it). Saved between runs.
    bool isDisabled(const juce::String& identifier) const { return disabled.contains(identifier); }
    void setDisabled(const juce::String& identifier, bool off);
    int disabledRevision = 0;   // counts changes, so that open lists know to rebuild
    bool find(const juce::String& identifier, juce::PluginDescription& result) const;

    // Message thread only. Returns nullptr (and fills `error`) if the plugin cannot be loaded.
    std::unique_ptr<juce::AudioPluginInstance> create(const juce::PluginDescription&, double sampleRate, juce::String& error);

    static juce::String identifierOf(const juce::PluginDescription& d) { return d.createIdentifierString(); }

private:
    void run() override;
    static juce::File dataFolder();
    void saveCache() const;

    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList list;
    juce::StringArray disabled;   // identifiers
};

// A floating window with a plugin's own editor.
class PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow(juce::AudioProcessor& processor, const juce::String& title, std::function<void()> onClose);
    void closeButtonPressed() override { if (closeCallback) closeCallback(); }

private:
    std::function<void()> closeCallback;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginWindow)
};
