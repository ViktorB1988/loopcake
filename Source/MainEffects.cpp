// Effects popup, mixer toggle, VST3 instruments / effects and their plugin windows
#include "MainComponent.h"
#include "MainCommon.h"
#include <map>

// The effects of a track are edited in a popup under its header's FX button.
void MainComponent::showEffectsPopup(int t)
{
    if (t < 0 || t >= (int) song.tracks.size())
        return;
    if (t != armedTrack)
        setArmedTrack(t);
    fxPanel.track = t;
    fxOpen = true;
    layoutEffectsPopup();
    fxPanel.setVisible(true);
    fxPanel.toFront(false);
    fxJustOpened = true;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->fxJustOpened = false; });
}

void MainComponent::closeEffectsPopup()
{
    if (!fxOpen)
        return;
    fxOpen = false;
    fxPanel.setVisible(false);
}

void MainComponent::layoutEffectsPopup()
{
    if (!fxOpen)
        return;
    if (fxPanel.track < 0 || fxPanel.track >= (int) song.tracks.size())
    {
        closeEffectsPopup();
        return;
    }
    const int cards = juce::jmin((int) song.tracks[(size_t) fxPanel.track].effects.size() + 1, maxEffects);
    const int w = juce::jmin(getWidth() - 16, 16 + (cards - 1) * 208 + (cards <= (int) song.tracks[(size_t) fxPanel.track].effects.size() ? 190 : 190));
    const int h = EffectsPanel::panelH;
    const auto a = timeline.getPosition() + timeline.effectAnchor(fxPanel.track);
    fxPanel.setBounds(juce::jlimit(8, juce::jmax(8, getWidth() - w - 8), a.x + 44 - w),
                      juce::jlimit(0, juce::jmax(0, getHeight() - h), a.y), w, h);
}

void MainComponent::toggleMixer()
{
    mixerOpen = !mixerOpen;
    if (mixerOpen)
    {
        // The mixer and the notes / steps panel are never open together.
        stopStepRecording();
        pianoRollOpen = stepsOpen = false;
        pianoRoll.setVisible(false);
        stepSeq.setVisible(false);
        fxOpen = false;
        fxPanel.setVisible(false);
    }
    mixer.setVisible(mixerOpen);
    resized();
}

void MainComponent::openEffectPicker(int t, bool belowHeader, bool thenShowPanel)
{
    if (t < 0 || t >= (int) song.tracks.size() || (int) song.tracks[(size_t) t].effects.size() >= maxEffects)
        return;

    std::vector<InstrumentPicker::Item> items;
    for (auto type : { EffectType::delay, EffectType::reverb, EffectType::chorus, EffectType::distortion, EffectType::compressor })
    {
        const auto& info = effectInfo(type);
        items.push_back({ info.name, info.detail, info.keywords, (int) type });
    }
    const auto vsts = pluginHost.effects();
    for (size_t k = 0; k < vsts.size(); ++k)
        items.push_back({ vsts[k].name, vsts[k].manufacturerName + "  -  VST3",
                          vsts[k].name + " " + vsts[k].manufacturerName + " " + vsts[k].category + " vst plugin", 100 + (int) k });

    picker.setSize(210, picker.getHeight());   // only five short entries: no need for the wide instrument list
    // The effects strip sits at the bottom, so the list opens upwards from its top edge.
    if (belowHeader)
    {
        // opened from the track header's FX button: drops down directly beneath it
        const auto a = timeline.getPosition() + timeline.effectAnchor(t);
        picker.setTopLeftPosition(juce::jlimit(0, juce::jmax(0, getWidth() - picker.getWidth()), a.x),
                                  juce::jlimit(0, juce::jmax(0, getHeight() - picker.getHeight()), a.y));
    }
    else
        picker.setTopLeftPosition(juce::jlimit(0, juce::jmax(0, getWidth() - picker.getWidth()), fxPanel.getX() + 8 + (int) song.tracks[(size_t) t].effects.size() * 208),   // under the "+ Add effect" card
                                  juce::jlimit(0, juce::jmax(0, getHeight() - picker.getHeight()), fxPanel.getBottom() + 2));
    picker.onHighlight = nullptr;
    picker.open(std::move(items), -1, [this, t, vsts, thenShowPanel](int id)
                {
                    if (id >= 100 && id - 100 < (int) vsts.size())
                        addVstEffect(t, vsts[(size_t) (id - 100)]);
                    else
                        addEffect(t, (EffectType) id);
                    if (thenShowPanel)
                        showEffectsPopup(t);
                    // The click that picked the effect also reaches the main window: it must not close the effects panel.
                    fxJustOpened = true;
                    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->fxJustOpened = false; });
                }, "Type to search effects...");
    pickerJustOpened = true;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->pickerJustOpened = false; });
}

void MainComponent::addEffect(int t, EffectType type)
{
    if (t < 0 || t >= (int) song.tracks.size() || type == EffectType::none)
        return;
    auto& fx = song.tracks[(size_t) t].effects;
    if ((int) fx.size() >= maxEffects)
        return;

    EffectSlot slot;
    slot.type = type;
    for (int k = 0; k < 3; ++k)
        slot.p[k] = effectInfo(type).defaults[k];
    fx.push_back(slot);
    recordEdit();
    syncEffects();
    fxPanel.flashSlot((int) fx.size() - 1);
    fxPanel.repaint();
}

void MainComponent::syncEffects()
{
    for (int t = 0; t < maxTracks; ++t)
        for (int i = 0; i < maxEffects; ++i)
        {
            EffectSlot* slot = (t < (int) song.tracks.size() && i < (int) song.tracks[(size_t) t].effects.size())
                                   ? &song.tracks[(size_t) t].effects[(size_t) i] : nullptr;

            if (slot != nullptr && slot->type == EffectType::vst)
            {
                if (slot->key == 0)
                    slot->key = nextFxKey++;

                if (loadedFxKey[t][i] != slot->key && failedFxKey[t][i] != slot->key)
                {
                    closePluginWindows();
                    juce::PluginDescription desc;
                    juce::String error;
                    std::unique_ptr<juce::AudioPluginInstance> plugin;
                    if (pluginHost.find(slot->vstId, desc))
                        plugin = pluginHost.create(desc, sequencer.getSampleRate(), error);
                    if (plugin != nullptr)
                    {
                        juce::MemoryBlock state;
                        if (state.fromBase64Encoding(slot->vstState) && state.getSize() > 0)
                            plugin->setStateInformation(state.getData(), (int) state.getSize());
                        sequencer.setPluginEffect(t, i, std::move(plugin), slot->bypass);
                        loadedFxKey[t][i] = slot->key;
                    }
                    else
                    {
                        sequencer.setPluginEffect(t, i, nullptr, false);
                        loadedFxKey[t][i] = 0;
                        failedFxKey[t][i] = slot->key;
                        if (!pluginHost.isScanning())
                            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Plugin not loaded", "Could not load \"" + juce::String(slot->vstName) + "\".");
                    }
                }
                const float p[3] = { 0, 0, 0 };
                sequencer.setEffect(t, i, EffectType::vst, slot->bypass, p);
                continue;
            }

            if (loadedFxKey[t][i] != 0)
            {
                closePluginWindows();
                loadedFxKey[t][i] = 0;
            }
            failedFxKey[t][i] = 0;

            if (slot != nullptr)
                sequencer.setEffect(t, i, slot->type, slot->bypass, slot->p);
            else
            {
                const float none[3] = { 0.0f, 0.0f, 0.0f };
                sequencer.setEffect(t, i, EffectType::none, false, none);
            }
        }
}

void MainComponent::syncInstrumentPlugins()
{
    for (int t = 0; t < maxTracks; ++t)
    {
        const bool wanted = t < (int) song.tracks.size() && song.tracks[(size_t) t].instrument == Instrument::vst;
        const std::string id = wanted ? song.tracks[(size_t) t].vstId : std::string();

        if (id.empty())
        {
            if (!loadedInstrId[t].empty())
            {
                closePluginWindows();
                sequencer.setInstrumentPlugin(t, nullptr);
                loadedInstrId[t].clear();
            }
            failedInstr[t] = false;
            continue;
        }
        if (id == loadedInstrId[t])
            continue;   // loaded already (or failed once; retried after the next plugin scan)

        closePluginWindows();
        juce::PluginDescription desc;
        juce::String error;
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        if (pluginHost.find(id, desc))
            plugin = pluginHost.create(desc, sequencer.getSampleRate(), error);
        if (plugin != nullptr)
        {
            juce::MemoryBlock state;
            if (state.fromBase64Encoding(song.tracks[(size_t) t].vstState) && state.getSize() > 0)
                plugin->setStateInformation(state.getData(), (int) state.getSize());
            sequencer.setInstrumentPlugin(t, std::move(plugin));
            failedInstr[t] = false;
        }
        else
        {
            sequencer.setInstrumentPlugin(t, nullptr);
            failedInstr[t] = true;
            if (!pluginHost.isScanning())
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Plugin not loaded",
                                                       "Could not load \"" + juce::String(song.tracks[(size_t) t].vstName) + "\"." + (error.isNotEmpty() ? "\n" + error : juce::String()));
        }
        loadedInstrId[t] = id;
    }
}

void MainComponent::setTrackVst(int t, const juce::PluginDescription& d)
{
    if (tracksLocked() || t < 0 || t >= (int) song.tracks.size())
        return;
    auto& tr = song.tracks[(size_t) t];
    tr.instrument = Instrument::vst;
    tr.vstId = PluginHost::identifierOf(d).toStdString();
    tr.vstName = d.name.toStdString();
    tr.vstState.clear();
    loadedInstrId[t].clear();   // always start a fresh instance
    syncEngines();
    recordEdit();
    openInstrumentPluginWindow(t);
}

void MainComponent::addVstEffect(int t, const juce::PluginDescription& d)
{
    if (t < 0 || t >= (int) song.tracks.size() || (int) song.tracks[(size_t) t].effects.size() >= maxEffects)
        return;
    EffectSlot slot;
    slot.type = EffectType::vst;
    slot.vstId = PluginHost::identifierOf(d).toStdString();
    slot.vstName = d.name.toStdString();
    song.tracks[(size_t) t].effects.push_back(slot);
    fxPanel.flashSlot((int) song.tracks[(size_t) t].effects.size() - 1);
    syncEffects();
    recordEdit();
    fxPanel.repaint();
    const int idx = (int) song.tracks[(size_t) t].effects.size() - 1;
    openPluginWindow(sequencer.getEffectPlugin(t, idx), "f" + juce::String(t) + "." + juce::String(idx), slot.vstName + " - " + song.tracks[(size_t) t].name);
}

void MainComponent::captureVstStates()
{
    auto encode = [](juce::AudioPluginInstance& p)
    {
        juce::MemoryBlock block;
        p.getStateInformation(block);
        return block.toBase64Encoding().toStdString();
    };
    for (int t = 0; t < (int) song.tracks.size() && t < maxTracks; ++t)
    {
        auto& tr = song.tracks[(size_t) t];
        if (tr.instrument == Instrument::vst)
            if (auto* p = sequencer.getInstrumentPlugin(t))
                tr.vstState = encode(*p);
        for (int i = 0; i < (int) tr.effects.size() && i < maxEffects; ++i)
            if (tr.effects[(size_t) i].type == EffectType::vst)
                if (auto* p = sequencer.getEffectPlugin(t, i))
                    tr.effects[(size_t) i].vstState = encode(*p);
    }
}

void MainComponent::openPluginWindow(juce::AudioPluginInstance* plugin, const juce::String& key, const juce::String& title)
{
    if (plugin == nullptr)
        return;
    if (auto it = pluginWindows.find(key); it != pluginWindows.end())
    {
        it->second->toFront(true);
        return;
    }
    pluginWindows[key] = std::make_unique<PluginWindow>(*plugin, title, [this, key]
    {
        // Closing the window: delete it after the current event, and count the edits as a change to save.
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this), key]
        {
            if (safe != nullptr)
            {
                safe->pluginWindows.erase(key);
                safe->dirty = true;
            }
        });
    });
}

void MainComponent::closePluginWindows()
{
    if (!pluginWindows.empty())
        dirty = true;
    pluginWindows.clear();
}

void MainComponent::openInstrumentPluginWindow(int t)
{
    if (t < 0 || t >= (int) song.tracks.size() || song.tracks[(size_t) t].instrument != Instrument::vst)
        return;
    openPluginWindow(sequencer.getInstrumentPlugin(t), "i" + juce::String(t),
                     juce::String(song.tracks[(size_t) t].vstName) + " - " + song.tracks[(size_t) t].name);
}
