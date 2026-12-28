// Effects popup, mixer toggle, VST3 instruments / effects and their plugin windows
#include "MainComponent.h"
#include "MainCommon.h"
#include "../engine/SongEdit.h"
#include <map>
#include "EnvPanel.h"
#include "ArpPanel.h"
#include "ToneBox.h"

namespace
{
    // Popup with one balance slider for a take lane (double-click the slider: centre).
    class LanePanBox : public juce::Component
    {
    public:
        std::function<void(float)> onChange;
        explicit LanePanBox(float pan)
        {
            setSize(240, 52);
            label.setText("Pan", juce::dontSendNotification);
            label.setColour(juce::Label::textColourId, Palette::text);
            addAndMakeVisible(label);
            slider.setSliderStyle(juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            slider.setRange(-1.0, 1.0, 0.01);
            slider.setDoubleClickReturnValue(true, 0.0);
            slider.setValue(pan, juce::dontSendNotification);
            slider.setColour(juce::Slider::trackColourId, Palette::accent);
            slider.onValueChange = [this] { if (onChange) onChange((float) slider.getValue()); };
            addAndMakeVisible(slider);
        }
        void paint(juce::Graphics& g) override { g.fillAll(Palette::bg); }
        void resized() override
        {
            auto r = getLocalBounds().reduced(12, 10);
            label.setBounds(r.removeFromLeft(50));
            slider.setBounds(r);
        }
    private:
        juce::Label label;
        juce::Slider slider;
    };
}

// Sound settings of one take lane. Whatever a lane does not set follows its track.
// what: 0 tone / decay, 1 envelope, 2 pan, 3 effects, 4 back to the track's settings.
void MainComponent::laneSetting(int t, int lane, int what)
{
    if (t < 0 || t >= (int) song.tracks.size() || lane < 0 || lane >= 16)
        return;
    const auto mouse = juce::Desktop::getMousePosition();
    const auto area = getLocalArea(nullptr, juce::Rectangle<int>(mouse.x, mouse.y, 1, 1));   // (in this window's coordinates, for the call-outs)
    const juce::String key = "lane" + juce::String(t) + "_" + juce::String(lane) + "_";

    auto ownSound = [this, t, lane]() -> LaneSettings&
    {
        auto& tr = song.tracks[(size_t) t];
        auto& ls = laneSettingsFor(tr, lane);
        if (!ls.ownSound)
        {
            ls.ownSound = true;   // starts from the track's tone and envelope
            ls.cutoff = tr.cutoff;
            ls.resonance = tr.resonance;
            ls.env = tr.env;
        }
        return ls;
    };

    const auto& tr = song.tracks[(size_t) t];
    const auto& cur = laneSettingsOf(tr, lane);
    if (what == 0)
    {
        auto panel = std::make_unique<ToneBox>(tr.instrument == Instrument::synth, cur.ownSound ? cur.cutoff : tr.cutoff, cur.ownSound ? cur.resonance : tr.resonance);
        panel->onChange = [this, t, ownSound, key](int which, float value)
        {
            if (t >= (int) song.tracks.size()) return;
            auto& ls = ownSound();
            (which == 0 ? ls.cutoff : ls.resonance) = value;
            publishSong(key + "tone");
            timeline.repaint();
        };
        juce::CallOutBox::launchAsynchronously(std::move(panel), area, this);
    }
    else if (what == 1)
    {
        auto panel = std::make_unique<EnvPanel>(cur.ownSound ? cur.env : tr.env, instrumentDefaultEnv(tr.instrument, cur.ownSound ? cur.resonance : tr.resonance),
                                                instrumentHasEnvelope(tr.instrument));
        panel->onChange = [this, t, ownSound, key](const Env& e)
        {
            if (t >= (int) song.tracks.size()) return;
            ownSound().env = e;
            publishSong(key + "env");
            timeline.repaint();
        };
        juce::CallOutBox::launchAsynchronously(std::move(panel), area, this);
    }
    else if (what == 2)
    {
        auto panel = std::make_unique<LanePanBox>(cur.ownPan ? cur.pan : 0.0f);
        panel->onChange = [this, t, lane, key](float pan)
        {
            if (t >= (int) song.tracks.size()) return;
            auto& ls = laneSettingsFor(song.tracks[(size_t) t], lane);
            ls.ownPan = pan != 0.0f;
            ls.pan = pan;
            publishSong(key + "pan");
            timeline.repaint();
        };
        juce::CallOutBox::launchAsynchronously(std::move(panel), area, this);
    }
    else if (what == 3)
        showEffectsPopup(t, lane);
    else if (what == 6)
        openLaneSound(t, lane);
    else if (what == 5)
    {
        auto panel = std::make_unique<ArpPanel>(cur.ownArp ? cur.arp : tr.arp);
        panel->onChange = [this, t, lane, key](const Arp& a)
        {
            if (t >= (int) song.tracks.size()) return;
            auto& ls = laneSettingsFor(song.tracks[(size_t) t], lane);
            ls.ownArp = true;
            ls.arp = a;
            publishSong(key + "arp");
            timeline.repaint();
        };
        juce::CallOutBox::launchAsynchronously(std::move(panel), area, this);
    }
    else if (what == 4)
    {
        auto& tk = song.tracks[(size_t) t];
        if (lane < (int) tk.laneSet.size())
        {
            const bool wasMuted = tk.laneSet[(size_t) lane].muted;   // (a mute is not a sound setting: it stays)
            const float volume = tk.laneSet[(size_t) lane].volume;          // (nor is the fader)
            tk.laneSet[(size_t) lane] = LaneSettings();
            tk.laneSet[(size_t) lane].volume = volume;
            tk.laneSet[(size_t) lane].muted = wasMuted;
            while (!tk.laneSet.empty() && tk.laneSet.back().isDefault())
                tk.laneSet.pop_back();
        }
        if (fxOpen && fxPanel.track == t && fxPanel.lane == lane)
            closeEffectsPopup();
        publishSong();
        syncEffects();
        timeline.repaint();
    }
}

// The effects of a track are edited in a popup under its header's FX button.
std::vector<EffectSlot>& MainComponent::fxList(int t, int lane)
{
    auto& tr = song.tracks[(size_t) t];
    if (lane < 0)
        return tr.effects;
    auto& ls = laneSettingsFor(tr, lane);
    if (!ls.ownFx)
    {
        ls.ownFx = true;   // starts as a copy of the track's built-in effects, so nothing changes in the sound
        ls.effects.clear();
        for (const auto& e : tr.effects)
            if (e.type != EffectType::vst)
                ls.effects.push_back(e);
        sequencer.setSong(playbackSong(), true);   // the lane now needs effects of its own in playback
    }
    return ls.effects;
}

void MainComponent::showEffectsPopup(int t, int lane)
{
    if (t < 0 || t >= (int) song.tracks.size())
        return;
    if (lane >= 0 && !laneSettingsOf(song.tracks[(size_t) t], lane).ownFx)
    {
        fxList(t, lane);   // switches the lane to its own effects
        publishSong();
        syncEffects();
    }
    if (t != armedTrack)
        setArmedTrack(t);
    fxPanel.track = t;
    fxPanel.lane = lane;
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
    const auto size = EffectsPanel::sizeFor(juce::jmin(fxPanel.numEffects() + 1, maxEffects), getWidth() - 16);
    const int w = size.x, h = size.y;
    if (fxPanel.lane >= 1)   // a lane's effects open right under that lane's FX button (left edges aligned)
    {
        const auto a = timeline.getPosition() + timeline.laneFxAnchor(fxPanel.track, fxPanel.lane);
        fxPanel.setBounds(juce::jlimit(8, juce::jmax(8, getWidth() - w - 8), a.x),
                          juce::jlimit(0, juce::jmax(0, getHeight() - h), a.y), w, h);
        return;
    }
    const auto a = timeline.getPosition() + timeline.effectAnchor(fxPanel.track);
    fxPanel.setBounds(juce::jlimit(8, juce::jmax(8, getWidth() - w - 8), a.x + 44 - w),
                      juce::jlimit(0, juce::jmax(0, getHeight() - h), a.y), w, h);
}

void MainComponent::toggleMixer()
{
    mixerOpen = !mixerOpen;
    if (mixerOpen)
    {
        if (! soundPinned)
        {
            soundOpen = false;
            soundPanel.setVisible(false);
            unfollowSound();
        }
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

// The lane the Sound view shows: only while its track is still the highlighted one and the lane is still there.
int MainComponent::shownSoundLane() const
{
    const int t = shownSoundTrack();
    return soundLane >= 1 && soundLaneTrack == t && t >= 0 && t < (int) song.tracks.size() && soundLane < laneCountOf(song.tracks[(size_t) t])
               ? soundLane : -1;
}

int MainComponent::shownSoundTrack() const
{
    return soundTrack >= 0 && soundTrack < (int) song.tracks.size() ? soundTrack : armedTrack;
}

// An open Sound view shows the sound of the clicked clip (its track, or its take lane); the highlighted track stays.
void MainComponent::followSound(int t, int lane)
{
    soundTrack = t;
    soundLane = lane >= 1 ? lane : -1;
    soundLaneTrack = t;
    if (! soundOpen)
        return;
    soundPanel.lane = shownSoundLane();
    soundPanel.refresh();
    resized();   // (the popup sits under its track or lane)
}

void MainComponent::openLaneSound(int t, int lane)
{
    const bool same = trackActive && shownSoundTrack() == t && shownSoundLane() == lane;
    soundTrack = -1;
    trackActive = true;
    setArmedTrack(t);
    syncEngines();
    soundLane = lane;
    soundLaneTrack = t;
    if (soundOpen && ! soundPinned && same)
        toggleSound();
    else if (! soundOpen)
        toggleSound();
    else
        resized();
    soundPanel.lane = shownSoundLane();
    soundPanel.refresh();
    soundJustOpened = true;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->soundJustOpened = false; });
}

// The Sound view changed the lane's stand-in: only what differs from what the lane plays now becomes its own.
void MainComponent::laneSoundEdited(const juce::String& key)
{
    const int lane = shownSoundLane();
    if (lane < 0)
        return;
    const int t = shownSoundTrack();
    auto& tr = song.tracks[(size_t) t];
    const auto& now = laneSettingsOf(tr, lane);
    const float cutoff = now.ownSound ? now.cutoff : tr.cutoff, resonance = now.ownSound ? now.resonance : tr.resonance;
    const Env env = now.ownSound ? now.env : tr.env, edited = laneSound.env;
    const bool sound = laneSound.cutoff != cutoff || laneSound.resonance != resonance || edited.custom != env.custom
                       || edited.attack != env.attack || edited.decay != env.decay || edited.sustain != env.sustain || edited.release != env.release;
    const bool volume = laneSound.volume != now.volume;
    if (! sound && ! volume)
        return;
    auto& ls = laneSettingsFor(tr, lane);
    if (sound)
    {
        ls.ownSound = true;
        ls.cutoff = laneSound.cutoff;
        ls.resonance = laneSound.resonance;
        ls.env = edited;
    }
    ls.volume = laneSound.volume;
    publishSong("lanesound" + juce::String(t * 100 + lane) + key, true);
    syncEngines();
    timeline.repaint();
}

void MainComponent::toggleSound()
{
    soundOpen = ! soundOpen;
    if (! soundOpen)
        soundTrack = soundLane = -1;
    if (soundOpen)   // (closing keeps where it was: docked or under the track header)
    {
        picker.close();
        fxOpen = false;
        fxPanel.setVisible(false);
    }
    soundPanel.pinned = soundPinned;
    hostSoundPanel();   // (docked right: it must know before it fills itself)
    soundPanel.refresh();
    soundPanel.setVisible(soundOpen);
    resized();
}

// The Sound view lives in the scrolling column while it is docked right, else directly in the window.
void MainComponent::hostSoundPanel()
{
    const bool right = soundPinned && soundSide;
    soundPanel.side = right;
    if (right && soundScroll.getViewedComponent() != &soundPanel)
        soundScroll.setViewedComponent(&soundPanel, false);
    else if (! right && soundScroll.getViewedComponent() == &soundPanel)
    {
        soundScroll.setViewedComponent(nullptr, false);
        addChildComponent(soundPanel);
    }
    soundPanel.setVisible(soundOpen);
    soundScroll.setVisible(soundOpen && right);
}

void MainComponent::pinSound(bool pin, bool right, bool floating)
{
    soundPinned = pin;
    soundSide = pin && right;
    soundFloat = pin && right && floating;
    soundPanel.floating = soundFloat;
    soundOpen = true;   // (unpinned it floats on; the x closes it)
    soundPanel.pinned = pin;
    hostSoundPanel();
    soundPanel.refresh();
    soundPanel.setVisible(soundOpen);
    resized();
}

void MainComponent::openEffectPicker(int t, bool belowHeader, bool thenShowPanel, int lane, bool pluginsOnly)
{
    if (t < 0 || t >= (int) song.tracks.size() || (int) fxList(t, lane).size() >= maxEffects)
        return;
    if (picker.auditions)
        picker.close();   // the instrument list is reused: what was being tried out ends first

    std::vector<InstrumentPicker::Item> items;
    for (auto type : { EffectType::delay, EffectType::reverb, EffectType::chorus, EffectType::distortion, EffectType::compressor })
    {
        const auto& info = effectInfo(type);
        items.push_back({ info.name, {}, info.keywords, (int) type });
    }
    if (pluginsOnly)   // (the card has its own buttons for the built-in ones)
        items.clear();
    const auto vsts = lane >= 0 ? decltype(pluginHost.effects())() : pluginHost.effects();   // (a lane has built-in effects only)
    for (size_t k = 0; k < vsts.size(); ++k)
        items.push_back({ vsts[k].name, {},
                          vsts[k].name + " " + vsts[k].manufacturerName + " " + vsts[k].category + " vst plugin", 100 + (int) k });

    picker.setSize(170, picker.getHeight());   // short names only: no need for the wide instrument list
    // The effects strip sits at the bottom, so the list opens upwards from its top edge.
    if (belowHeader)
    {
        // opened from the track header's FX button: drops down directly beneath it
        const auto a = timeline.getPosition() + timeline.effectAnchor(t);
        picker.setTopLeftPosition(juce::jlimit(0, juce::jmax(0, getWidth() - picker.getWidth()), a.x),
                                  juce::jlimit(0, juce::jmax(0, getHeight() - picker.getHeight()), a.y));
    }
    else
    {
        // next to the "+ Add effect" card of the chain that asked: the popup's or the Sound view's
        const auto& chain = fxOpen ? fxPanel : soundChain;
        auto a = getLocalArea(&chain, chain.addCardRect());
        if (! fxOpen && soundWindow != nullptr)   // the Sound view is a window over this one: the list opens beside it
        {
            const auto over = getLocalArea(nullptr, soundPlace = floatPlace(1));
            a.setX(over.getX() - picker.getWidth() - 8 >= 0 ? over.getX() - picker.getWidth() - 8 : over.getRight() + 8);
        }
        picker.setTopLeftPosition(juce::jlimit(0, juce::jmax(0, getWidth() - picker.getWidth()), a.getX()),
                                  juce::jlimit(0, juce::jmax(0, getHeight() - picker.getHeight()), a.getBottom() + 8));
    }
    picker.onHighlight = nullptr;
    picker.auditions = false;
    picker.searchable = pluginsOnly;   // (there may be many plugins)
    picker.onPin = nullptr;
    picker.onPinBottom = nullptr;
    picker.open(std::move(items), -1, [this, t, vsts, thenShowPanel, lane](int id)
                {
                    if (id >= 100 && id - 100 < (int) vsts.size())
                        addVstEffect(t, vsts[(size_t) (id - 100)]);
                    else
                        addEffect(t, (EffectType) id, lane);
                    if (thenShowPanel)
                        showEffectsPopup(t, lane);
                    // The click that picked the effect also reaches the main window: it must not close the effects panel.
                    fxJustOpened = true;
                    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->fxJustOpened = false; });
                }, "Type to search effects...");
    pickerJustOpened = true;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe != nullptr) safe->pickerJustOpened = false; });
}

void MainComponent::addEffect(int t, EffectType type, int lane)
{
    if (t < 0 || t >= (int) song.tracks.size() || type == EffectType::none)
        return;
    auto& fx = fxList(t, lane);
    if ((int) fx.size() >= maxEffects)
        return;

    EffectSlot slot;
    slot.type = type;
    for (int k = 0; k < 3; ++k)
        slot.p[k] = effectInfo(type).defaults[k];
    fx.push_back(slot);
    recordEdit();
    syncEffects();
    flashEffect((int) fx.size() - 1, lane);
    refreshChains();
}

void MainComponent::flashEffect(int slot, int lane)
{
    fxPanel.flashSlot(slot);
    if (lane < 0)
        soundChain.flashSlot(slot);
}

void MainComponent::refreshChains()
{
    fxPanel.repaint();
    if (soundOpen)
        soundPanel.refresh();
}

void MainComponent::moveEffect(int t, int from, int to, int lane)
{
    if (t < 0 || t >= (int) song.tracks.size())
        return;
    auto& fx = fxList(t, lane);
    if (from < 0 || from >= (int) fx.size() || to < 0 || to >= (int) fx.size() || from == to)
        return;
    if (lane < 0 && t < maxTracks)
    {
        captureVstStates();
        committed = song;   // undoing the move brings back the presets as they are now
        closePluginWindows();
        // The plugins of the slots in between change places: they wait in the cache, so none is loaded again.
        for (int i = juce::jmin(from, to); i <= juce::jmax(from, to); ++i)
            if (loadedFxKey[t][i] != 0)
            {
                cachePlugin(fx[(size_t) i].vstId, fx[(size_t) i].vstState, sequencer.takePluginEffect(t, i));
                loadedFxKey[t][i] = 0;
            }
    }
    const auto moved = fx[(size_t) from];
    fx.erase(fx.begin() + from);
    fx.insert(fx.begin() + to, moved);
    recordEdit();
    syncEffects();
    refreshChains();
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
                    const LoadingSpinner::Scope spinning(loadingSpinner, *this);
                    juce::PluginDescription desc;
                    juce::String error;
                    auto plugin = takeCachedPlugin(slot->vstId, slot->vstState);
                    const bool cached = plugin != nullptr;
                    if (! cached && pluginHost.find(slot->vstId, desc))
                        plugin = pluginHost.create(desc, sequencer.getSampleRate(), error);
                    if (plugin != nullptr)
                    {
                        juce::MemoryBlock state;
                        if (! cached && state.fromBase64Encoding(slot->vstState) && state.getSize() > 0)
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
    sequencer.applyLaneEffects(song);   // take lanes with effects of their own
}

bool MainComponent::applyPluginState(juce::AudioPluginInstance* p, const std::string& saved)
{
    juce::MemoryBlock state, current;
    if (p == nullptr || ! state.fromBase64Encoding(saved) || state.getSize() == 0)
        return false;   // nothing saved: only a new instance has the plugin's default settings
    p->getStateInformation(current);
    if (current != state)   // (a sampler may reload its samples on every setStateInformation)
    {
        const LoadingSpinner::Scope spinning(loadingSpinner, *this);
        p->setStateInformation(state.getData(), (int) state.getSize());
    }
    return true;
}

void MainComponent::cachePlugin(const std::string& id, const std::string& state, std::unique_ptr<juce::AudioPluginInstance> plugin)
{
    if (plugin == nullptr || id.empty())
        return;
    plugin->releaseResources();
    pluginCache.push_back({ id, state, std::move(plugin) });
}

std::unique_ptr<juce::AudioPluginInstance> MainComponent::takeCachedPlugin(const std::string& id, const std::string& state)
{
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    auto found = pluginCache.end();
    if (! state.empty())
        for (auto it = pluginCache.begin(); it != pluginCache.end(); ++it)
            if (it->id == id && (found == pluginCache.end() || it->state == state))   // best the one with these settings
                found = it;
    if (found != pluginCache.end())
    {
        plugin = std::move(found->plugin);
        pluginCache.erase(found);
        applyPluginState(plugin.get(), state);
    }
    else if (SongEdit::isNovationPlay(id))   // a new instance is about to be made, and there must never be two of Play
        std::erase_if(pluginCache, [](const CachedPlugin& c) { return SongEdit::isNovationPlay(c.id); });
    return plugin;
}

// A plugin stays loaded as long as an open project uses it: as many instances of it as the project that uses it most.
void MainComponent::trimPluginCache()
{
    std::map<std::string, int> wanted;
    for (int k = 0; k < juce::jmax(1, (int) projects.size()); ++k)
    {
        const bool live = k == activeProject || projects.empty();
        std::map<std::string, int> uses;
        for (const auto& t : (live ? song : projects[(size_t) k].song).tracks)
        {
            if (t.instrument == Instrument::vst)
                ++uses[t.vstId];
            for (const auto& fx : t.effects)
                if (fx.type == EffectType::vst)
                    ++uses[fx.vstId];
        }
        for (const auto& [id, n] : uses)
            wanted[id] = juce::jmax(wanted[id], SongEdit::isNovationPlay(id) ? 1 : n);
    }

    // What the project on screen has loaded counts as well.
    for (int t = 0; t < maxTracks && t < (int) song.tracks.size(); ++t)
    {
        const auto& tr = song.tracks[(size_t) t];
        if (sequencer.getInstrumentPlugin(t) != nullptr)
            --wanted[loadedInstrId[t]];
        for (int i = 0; i < maxEffects && i < (int) tr.effects.size(); ++i)
            if (sequencer.getEffectPlugin(t, i) != nullptr)
                --wanted[tr.effects[(size_t) i].vstId];
    }

    // The ones used last are kept.
    for (int k = (int) pluginCache.size(); --k >= 0;)
        if (--wanted[pluginCache[(size_t) k].id] < 0)
            pluginCache.erase(pluginCache.begin() + k);
}

// Loading a plugin takes long, so none is thrown away when the project changes: one that the next project uses on the same
// track (and effect slot) stays where it is and only gets that project's settings, the others go into the cache.
void MainComponent::reusePlugins(Song& next)
{
    endFavouriteTrial();   // (the slots hold the tracks' own plugins again)
    for (int t = 0; t < maxTracks; ++t)
    {
        Track* track = t < (int) next.tracks.size() ? &next.tracks[(size_t) t] : nullptr;
        const Track* was = t < (int) song.tracks.size() ? &song.tracks[(size_t) t] : nullptr;
        if (! (track != nullptr && track->instrument == Instrument::vst && track->vstId == loadedInstrId[t]
               && applyPluginState(sequencer.getInstrumentPlugin(t), track->vstState)))
        {
            if (! loadedInstrId[t].empty())
                cachePlugin(loadedInstrId[t], was != nullptr && was->vstId == loadedInstrId[t] ? was->vstState : std::string(),
                            sequencer.takeInstrumentPlugin(t));
            loadedInstrId[t].clear();
        }

        for (int i = 0; i < maxEffects; ++i)
        {
            if (loadedFxKey[t][i] == 0)
                continue;
            const EffectSlot* old = was != nullptr && i < (int) was->effects.size() ? &was->effects[(size_t) i] : nullptr;
            EffectSlot* slot = track != nullptr && i < (int) track->effects.size() ? &track->effects[(size_t) i] : nullptr;
            const bool known = old != nullptr && old->key == loadedFxKey[t][i];
            if (known && slot != nullptr && slot->type == EffectType::vst && old->vstId == slot->vstId
                && applyPluginState(sequencer.getEffectPlugin(t, i), slot->vstState))
            {
                if (slot->key == 0)
                    slot->key = nextFxKey++;
                loadedFxKey[t][i] = slot->key;
            }
            else
            {
                auto plugin = sequencer.takePluginEffect(t, i);
                if (known)
                    cachePlugin(old->vstId, old->vstState, std::move(plugin));
                loadedFxKey[t][i] = 0;
            }
        }
    }
}

void MainComponent::syncInstrumentPlugins()
{
    endFavouriteTrial();   // (syncEngines tries it again afterwards)
    // First let go of every instance that is about to be replaced or dropped, before any is created, so there are never
    // two copies of Play, not even for a moment. The slot is checked: moving or deleting a track and opening a project
    // clear loadedInstrId while the instance is still in its slot.
    const int play = SongEdit::playTrack(song);
    for (int t = 0; t < maxTracks; ++t)
    {
        const bool wanted = t < (int) song.tracks.size() && song.tracks[(size_t) t].instrument == Instrument::vst;
        const bool keep = wanted && song.tracks[(size_t) t].vstId == loadedInstrId[t] && (t == play || ! SongEdit::isNovationPlay(loadedInstrId[t]));
        if (! keep && sequencer.getInstrumentPlugin(t) != nullptr)
        {
            closePluginWindows();
            sequencer.setInstrumentPlugin(t, nullptr);
            loadedInstrId[t].clear();
        }
    }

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
        if (t != play && SongEdit::isNovationPlay(id))   // a second track with Play (duplicated track, older project): stays silent
        {
            loadedInstrId[t].clear();
            statusMessage = "Play can only run on one track: \"" + juce::String(song.tracks[(size_t) t].name) + "\" stays silent.";
            statusMessageUntilMs = juce::Time::getMillisecondCounter() + 5000;
            continue;
        }

        closePluginWindows();
        const LoadingSpinner::Scope spinning(loadingSpinner, *this);
        juce::PluginDescription desc;
        juce::String error;
        auto plugin = takeCachedPlugin(id, song.tracks[(size_t) t].vstState);
        const bool cached = plugin != nullptr;
        if (! cached && pluginHost.find(id, desc))
            plugin = pluginHost.create(desc, sequencer.getSampleRate(), error);
        if (plugin != nullptr)
        {
            juce::MemoryBlock state;
            if (! cached && state.fromBase64Encoding(song.tracks[(size_t) t].vstState) && state.getSize() > 0)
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
    if (const int other = SongEdit::playTrack(song); other >= 0 && other != t && SongEdit::isNovationPlay(PluginHost::identifierOf(d).toStdString()))
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Play is already in use",
                                               "\"" + juce::String(song.tracks[(size_t) other].name) + "\" already uses Play. A second copy crashes Loopcake, so only one track can have it.");
        return;
    }
    auto& tr = song.tracks[(size_t) t];
    const auto id = PluginHost::identifierOf(d).toStdString();
    const bool same = tr.vstId == id;
    // The plugin the track is playing was picked again: keep it as it is (preset and all) and just show its window.
    if (same && tr.instrument == Instrument::vst && sequencer.getInstrumentPlugin(t) != nullptr)
    {
        openInstrumentPluginWindow(t);
        return;
    }
    tr.instrument = Instrument::vst;
    tr.vstId = id;
    tr.vstName = d.name.toStdString();
    if (! same)
        tr.vstState.clear();   // back to the plugin the track had before: its settings come back
    loadedInstrId[t].clear();   // start a new instance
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
    flashEffect((int) song.tracks[(size_t) t].effects.size() - 1, -1);
    syncEffects();
    recordEdit();
    refreshChains();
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
        if (tr.instrument == Instrument::vst && t != trialPluginTrack)   // (not the settings of a tried favourite)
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
                safe->noteCloudEdit();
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
    endInstrumentTrial();   // the track's own plugin, not one being tried
    if (t < 0 || t >= (int) song.tracks.size() || song.tracks[(size_t) t].instrument != Instrument::vst)
        return;
    openPluginWindow(sequencer.getInstrumentPlugin(t), "i" + juce::String(t),
                     juce::String(song.tracks[(size_t) t].vstName) + " - " + song.tracks[(size_t) t].name);
}
