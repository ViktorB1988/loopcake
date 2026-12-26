#include "PluginHost.h"
#include "Palette.h"
#include "PluginSafety.h"

PluginHost::PluginHost() : juce::Thread("Plugin scan")
{
    disabled.addLines(dataFolder().getChildFile("disabled-plugins.txt").loadFileAsString());
    disabled.removeEmptyStrings();
    formats.addFormat(new juce::VST3PluginFormat());
    list.setCustomScanner(PluginSafety::makeScanner());   // plugins are probed in a helper process

    const auto cache = dataFolder().getChildFile("plugins.xml");
    if (cache.existsAsFile())
        if (auto xml = juce::XmlDocument::parse(cache))
            list.recreateFromXml(*xml);
}

PluginHost::~PluginHost()
{
    stopThread(4000);
}

juce::File PluginHost::dataFolder()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW");
    dir.createDirectory();
    return dir;
}

void PluginHost::saveCache() const
{
    if (auto xml = list.createXml())
        xml->writeTo(dataFolder().getChildFile("plugins.xml"));
}

void PluginHost::startScan(bool full)
{
    if (isThreadRunning())
        return;
    if (full)
    {
        list.clear();
        list.clearBlacklistedFiles();
    }
    startThread(juce::Thread::Priority::background);
}

void PluginHost::run()
{
    for (auto* format : formats.getFormats())
    {
        juce::PluginDirectoryScanner scanner(list, *format, format->getDefaultLocationsToSearch(), true, juce::File(), true);
        juce::String name;
        while (!threadShouldExit() && scanner.scanNextFile(true, name))
        {}
    }
    saveCache();

    if (!threadShouldExit() && onScanFinished)
        juce::MessageManager::callAsync([this] { if (onScanFinished) onScanFinished(); });
}

std::vector<juce::PluginDescription> PluginHost::allOf(bool instrument) const
{
    std::vector<juce::PluginDescription> out;
    for (const auto& d : list.getTypes())
        if (d.isInstrument == instrument)
            out.push_back(d);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.name.compareIgnoreCase(b.name) < 0; });
    return out;
}

std::vector<juce::PluginDescription> PluginHost::instruments() const
{
    auto out = allOf(true);
    out.erase(std::remove_if(out.begin(), out.end(), [this](const auto& d) { return isDisabled(identifierOf(d)); }), out.end());
    return out;
}

std::vector<juce::PluginDescription> PluginHost::effects() const
{
    auto out = allOf(false);
    out.erase(std::remove_if(out.begin(), out.end(), [this](const auto& d) { return isDisabled(identifierOf(d)); }), out.end());
    return out;
}

void PluginHost::setDisabled(const juce::String& identifier, bool off)
{
    if (off)
        disabled.addIfNotAlreadyThere(identifier);
    else
        disabled.removeString(identifier);
    ++disabledRevision;
    dataFolder().getChildFile("disabled-plugins.txt").replaceWithText(disabled.joinIntoString("\n"));
}

bool PluginHost::find(const juce::String& identifier, juce::PluginDescription& result) const
{
    if (auto d = list.getTypeForIdentifierString(identifier))
    {
        result = *d;
        return true;
    }
    return false;
}

std::unique_ptr<juce::AudioPluginInstance> PluginHost::create(const juce::PluginDescription& d, double sampleRate, juce::String& error)
{
    return formats.createPluginInstance(d, sampleRate, 512, error);
}

// ---------------------------------------------------------------- window

PluginWindow::PluginWindow(juce::AudioProcessor& processor, const juce::String& title, std::function<void()> onClose)
    : DocumentWindow(title, Palette::bg, DocumentWindow::closeButton), closeCallback(std::move(onClose))
{
    setUsingNativeTitleBar(true);
    juce::AudioProcessorEditor* editor = processor.hasEditor() ? processor.createEditorIfNeeded() : nullptr;
    if (editor == nullptr)
        editor = new juce::GenericAudioProcessorEditor(processor);
    setContentOwned(editor, true);
    setResizable(editor->isResizable(), false);
    centreWithSize(getWidth(), getHeight());
    setVisible(true);
    toFront(true);
}
