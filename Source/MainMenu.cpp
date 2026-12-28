// The menu bar
#include "MainComponent.h"
#include "MainCommon.h"
#include "../engine/SongEdit.h"

namespace { constexpr int trackHeightPercents[] = { 70, 85, 100, 125, 150, 200 }; }   // track height presets, in % of the default

juce::StringArray MainComponent::AppMenu::getMenuBarNames()
{
    return { "File", "Edit", "Track", "Transport", "View", "Settings" };
}

juce::PopupMenu MainComponent::AppMenu::getMenuForIndex(int index, const juce::String&)
{
    juce::PopupMenu m;
    auto& o = owner;
    const bool hasClip = o.timeline.selectedClip >= 0;
    switch (index)
    {
        case 0:
            m.addItem(1, "New project\tCtrl+N  /  Ctrl+P");
            m.addItem(2, "Open...\tCtrl+O");
            m.addItem(26, "Close project\tCtrl+W");
            m.addSeparator();
            m.addItem(3, "Save\tCtrl+S");
            {
                juce::PopupMenu saveAs;
                saveAs.addItem(4, "On this computer...\tCtrl+Shift+S");
                saveAs.addItem(54, "In cloud (" + Cloud::serverName(cloudServer()) + ")");
                m.addSubMenu("Save as", saveAs);
            }
            m.addSeparator();
            {
                const auto server = cloudServer();
                const auto name = Cloud::serverName(server);
                const bool own = server != Cloud::defaultServer() && server != Cloud::qaServer();
                juce::PopupMenu cloud, servers;
                cloud.addItem(53, "Open...");
                cloud.addItem(199, "Auto-save", true, o.cloudAutoSave);
                cloud.addSeparator();
                servers.addItem(64, "LIVE", true, server == Cloud::defaultServer());
                servers.addItem(65, "QA", true, server == Cloud::qaServer());
                if (own)
                    servers.addItem(59, server, false, true);
                cloud.addSubMenu("Server", servers);
                cloud.addItem(55, "Account...");
                m.addSubMenu("Cloud (" + name + ")", cloud);
                juce::PopupMenu exports;
                exports.addItem(6, "MIDI file...");
                exports.addItem(7, "WAV (audio)...");
                m.addSubMenu("Export", exports);
            }
            m.addItem(58, "Demo song");
            m.addSeparator();
            m.addItem(5, "Quit");
            break;
        case 1:
            m.addItem(10, "Undo\tCtrl+Z", !o.undoStack.empty());
            m.addItem(11, "Redo\tCtrl+Y", !o.redoStack.empty());
            m.addSeparator();
            m.addItem(16, "Cut\tCtrl+X", hasClip);
            m.addItem(17, "Copy\tCtrl+C", hasClip);
            m.addItem(18, "Paste\tCtrl+V", o.haveClipboardClip);
            m.addItem(13, "Duplicate\tD", hasClip);
            m.addItem(15, "Delete\tDel", hasClip);
            m.addSeparator();
            m.addItem(12, "Edit notes\tEnter", hasClip);
            m.addItem(14, "Split at playhead\tS", hasClip);
            m.addItem(19, "Loop clip\tL", hasClip, hasClip && o.song.tracks[(size_t) o.timeline.selectedClipTrack].clips[(size_t) o.timeline.selectedClip].patternLength > 0.0);
            {
                juce::PopupMenu more;
                more.addItem(191, "Combine highlighted clips", SongEdit::canCombine(o.song, o.timeline.allSelected()));
                more.addItem(190, "Keep only this take", o.hasOtherTakes());
                if (o.projects.size() > 1)
                {
                    juce::PopupMenu to;
                    for (int i = 0; i < (int) o.projects.size(); ++i)
                        if (i != o.activeProject)
                        {
                            const auto& f = o.projects[(size_t) i].file;
                            to.addItem(300 + i, f == juce::File() ? juce::String("Untitled") : f.getFileNameWithoutExtension(), hasClip);
                        }
                    more.addSubMenu("Copy to project", to, hasClip);
                }
                m.addSubMenu("More clip actions", more);
                m.addSeparator();
                double a = 0.0, b = 0.0;
                const bool inSection = SongEdit::sectionAt(o.song, o.sequencer.getPositionBeats(), a, b);
                juce::PopupMenu sections, rep;
                sections.addItem(150, "Add marker at playhead\tK");
                rep.addItem(151, "once more", inSection);
                rep.addItem(152, "2 more times", inSection);
                rep.addItem(153, "3 more times", inSection);
                rep.addItem(154, "7 more times", inSection);
                sections.addSubMenu("Repeat section at playhead", rep, inSection);
                m.addSubMenu("Sections", sections);
            }
            break;
        case 2:
            m.addItem(20, "Add track\tT");
            m.addItem(192, "Add lane\tCtrl+L");
            m.addSeparator();
            m.addItem(21, "Instrument...\tI");
            m.addItem(57, "Sound...");
            m.addItem(22, "Add effect...");
            m.addItem(56, "Arpeggiator...");
            m.addItem(25, "Plugin window\tP", o.song.tracks[(size_t) o.armedTrack].instrument == Instrument::vst);
            m.addSeparator();
            m.addItem(24, "Rename\tF2");
            {
                const int now = o.song.tracks[(size_t) o.armedTrack].colour;
                juce::PopupMenu colours;
                colours.addItem(400, "Default", true, now < 0);
                colours.addSeparator();
                for (int k = 0; k < Palette::numSwatches; ++k)
                {
                    juce::PopupMenu::Item item(juce::String(juce::CharPointer_UTF8("\xe2\x97\x8f  ")) + Palette::swatchName(k));   // a coloured dot and the name
                    item.itemID = 401 + k;
                    item.colour = Palette::swatch(k);
                    item.isTicked = now == k;
                    colours.addItem(item);
                }
                m.addSubMenu("Colour", colours);
            }
            m.addItem(23, "Next track\tTab");
            m.addSeparator();
            {
                juce::PopupMenu chords;
                chords.addItem(70, "Chord mode (one key plays a chord)\tH", true, o.chordMode.load());
                {
                    juce::PopupMenu keys;
                    for (int mode = 0; mode < 2; ++mode)
                    {
                        if (mode == 1) keys.addSeparator();
                        for (int k = 0; k < 12; ++k)
                            keys.addItem(100 + mode * 12 + k, juce::String(Music::keyName(k, mode == 1)), true,
                                         o.chordKeyTonic == k && o.chordKeyMinor == (mode == 1));
                    }
                    chords.addSubMenu("Key for empty tracks", keys);
                }
                m.addSubMenu("Chords", chords);
            }
            break;
        case 3:
            m.addItem(30, "Play / stop\tSpace");
            m.addItem(31, "Record\tR");
            m.addItem(38, "Loop", true, o.loopEnabled);
            m.addSeparator();
            m.addItem(32, "Go to start\tHome");
            m.addItem(35, "Go to end\tEnd");
            m.addItem(36, "Show position line\tJ");
            m.addSeparator();
            {
                juce::PopupMenu click;
                click.addItem(33, "On\tM", true, o.sequencer.isMetronomeOn());
                click.addSeparator();
                static const char* speedNames[] = { "Half speed (every 2 beats)", "Normal (every beat)", "Double (1/8 notes)", "Four times (1/16 notes)" };
                static const double speedSteps[] = { 2.0, 1.0, 0.5, 0.25 };
                for (int k = 0; k < 4; ++k)
                    click.addItem(80 + k, speedNames[k], true, o.sequencer.getClickStep() == speedSteps[k]);
                m.addSubMenu("Metronome", click);
                juce::PopupMenu rec;
                rec.addItem(34, "Count-in first", true, o.countIn);
                rec.addItem(37, "Quantize notes", true, o.quantizeRec);
                rec.addSectionHeader("Quantize grid");
                static const char* gridNames[] = { "1/4 note", "1/8 note", "1/16 note", "1/32 note" };
                for (int k = 0; k < 4; ++k)
                    rec.addItem(60 + k, gridNames[k], true, o.quantizeIndex == k);
                m.addSubMenu("Recording", rec);
            }
            break;
        case 4:
            m.addItem(41, "Piano roll\tEnter", hasClip, o.pianoRollOpen);
            m.addItem(46, "Step sequencer\tG", true, o.stepsOpen);
            m.addItem(42, "Mixer\tX", true, o.mixerOpen);
            m.addItem(900, "Melodies for inspiration", true, o.melodiesOpen && ! o.melodyPanel.beats);
            m.addItem(906, "Beats for inspiration", true, o.melodiesOpen && o.melodyPanel.beats);
            m.addItem(903, "Beat builder...");
            m.addSeparator();
            {
                juce::PopupMenu zoom, look;
                zoom.addItem(43, "In\t+");
                zoom.addItem(44, "Out\t-");
                zoom.addItem(45, "Reset\t0");
                m.addSubMenu("Zoom", zoom);
                juce::PopupMenu themes;
                for (int k = 0; k < Palette::numThemes; ++k)
                    themes.addItem(140 + k, Palette::themeName(k), true, Palette::currentTheme == k);
                look.addSubMenu("Theme", themes);
                juce::PopupMenu sizes;
                for (int k = 0; k < (int) std::size(Palette::uiPercents); ++k)
                    sizes.addItem(2000 + k, juce::String(Palette::uiPercents[k]) + " %", true, Palette::uiPercent == Palette::uiPercents[k]);
                look.addSubMenu("Interface size", sizes);
                juce::PopupMenu fonts;
                for (int k = 0; k < (int) std::size(Palette::fontPercents); ++k)   // all text, in proportion: 100 % = as designed
                    fonts.addItem(180 + k, juce::String(Palette::fontPercents[k]) + " %", true, Palette::fontPercent == Palette::fontPercents[k]);
                look.addSubMenu("Font size", fonts);
                juce::PopupMenu heights;
                for (int k = 0; k < (int) std::size(trackHeightPercents); ++k)   // 100 % = the default height (80 px)
                    heights.addItem(170 + k, juce::String(trackHeightPercents[k]) + " %", true, o.timeline.trackHeight == (int) std::lround(80.0 * trackHeightPercents[k] / 100.0));
                look.addSubMenu("Track height", heights);
                look.addItem(194, "Different colour per track", true, o.colourPerTrack);
                m.addSubMenu("Appearance", look);
            }
            break;
        case 5:
            m.addItem(8, "Audio settings...\tCtrl+,");
            m.addSeparator();
            m.addItem(9, "MIDI input devices...");
            m.addItem(902, "Reconnect Launchkey");
            m.addItem(50, "MIDI learn...");
            m.addItem(197, "Virtual keyboard\tCtrl+K", true, o.virtualKeyboard);
            m.addSeparator();
            {
                juce::PopupMenu scan;
                scan.addItem(51, "Scan for new ones");
                scan.addItem(52, "Full rescan");
                scan.addSeparator();
                scan.addItem(66, "Enable or disable...");
                m.addSubMenu("VST3 plugins", scan);
            }
            break;
    }
    // "Save\tCtrl+S": the shortcut goes to the right edge, apart from the item's name.
    for (juce::PopupMenu::MenuItemIterator it(m, true); it.next();)
    {
        auto& item = it.getItem();
        if (item.text.containsChar('\t'))
        {
            item.shortcutKeyDescription = item.text.fromFirstOccurrenceOf("\t", false, false);
            item.text = item.text.upToFirstOccurrenceOf("\t", false, false);
        }
    }
    return m;
}

void MainComponent::AppMenu::menuItemSelected(int id, int)
{
    auto& o = owner;
    if (id >= 100 && id < 124)
    {
        o.chordKeyTonic = (id - 100) % 12;
        o.chordKeyMinor = id >= 112;
        o.updateChordScale();
        o.grabKeyboardFocus();
        return;
    }
    if (id >= 170 && id < 170 + (int) std::size(trackHeightPercents))
    {
        o.timeline.setTrackHeight((int) std::lround(80.0 * trackHeightPercents[id - 170] / 100.0));
        return;
    }
    if (id >= 180 && id < 180 + (int) std::size(Palette::fontPercents))
    {
        Palette::fontPercent = Palette::fontPercents[id - 180];
        o.resized();
        o.timeline.repaint();   // (its cached picture is redrawn)
        o.repaint();
        o.saveSettingsIfChanged();
        return;
    }
    if (id >= 300 && id < 300 + 64)
    {
        o.copyClipsToProject(id - 300);
        return;
    }
    if (id >= 400 && id < 401 + Palette::numSwatches)   // the colour of the active track
    {
        o.timeline.onSetTrackColour(o.armedTrack, id == 400 ? -1 : id - 401);
        return;
    }
    if (id >= 2000 && id < 2000 + (int) std::size(Palette::uiPercents))
    {
        Palette::applyUiScale(Palette::uiPercents[id - 2000]);
        o.resized();
        o.repaint();
        return;
    }
    if (id >= 140 && id < 140 + Palette::numThemes)
    {
        o.setTheme(id - 140);
        return;
    }
    switch (id)
    {
        case 1:  o.newProject(); break;
        case 2:  o.openProject(); break;
        case 26: o.closeProject(o.activeProject); break;
        case 3:  o.saveProject(false); break;
        case 4:  o.saveProject(true); break;
        case 5:  o.requestQuit(); break;
        case 53: o.cloudOpen(); return;
        case 54: o.cloudSave(); return;
        case 199: o.cloudAutoSave = !o.cloudAutoSave; return;
        case 58: o.openDemoSong(); return;
        case 56: o.timeline.ensureTrackVisible(o.armedTrack); o.timeline.onOpenArp(o.armedTrack, o.timeline.arpScreenArea(o.armedTrack)); return;
        case 57: o.timeline.ensureTrackVisible(o.armedTrack); o.timeline.onOpenSound(o.armedTrack); return;
        case 55: o.cloudAccount(); return;
        case 64: o.selectCloudServer(Cloud::defaultServer()); return;
        case 65: o.selectCloudServer(Cloud::qaServer()); return;
        case 6:  o.exportMidi(); break;
        case 8:  o.openAudioSettings(); return;
        case 9:  o.openMidiSettings(); return;
        case 66: o.choosePlugins(); return;
        case 51: o.scanPlugins(false); return;
        case 52: o.scanPlugins(true); return;
        case 50: o.openMidiLearn(); return;
        case 197: o.toggleVirtualKeyboard(); return;
        case 198: o.clipPanelOpen ? o.closeClipSoundPanel() : o.openClipSoundPanel(); return;
        case 7:  o.exportWav(); break;
        case 10: o.undo(); break;
        case 11: o.redo(); break;
        case 12: case 41: o.openPianoRoll(); break;
        case 13: o.duplicateSelectedClip(); break;
        case 19: o.toggleLoopSelectedClip(); break;
        case 16: o.cutSelectedClip(); break;
        case 17: o.copySelectedClip(); break;
        case 18: o.pasteClip(); break;
        case 14: o.splitSelectedClip(); break;
        case 15: o.deleteSelectedClip(); break;
        case 190: o.keepOnlySelectedTake(); break;
        case 191: o.combineSelectedClips(); break;
        case 195: o.createSectionFromSelection(); break;
        case 193: o.toggleMuteSelectedClips(); break;
        case 150: o.addMarkerAt(o.sequencer.getPositionBeats()); return;
        case 151: o.repeatSectionAtPlayhead(1); break;
        case 152: o.repeatSectionAtPlayhead(2); break;
        case 153: o.repeatSectionAtPlayhead(3); break;
        case 154: o.repeatSectionAtPlayhead(7); break;
        case 20: o.addTrack(); break;
        case 192: if (o.armedTrack >= 0 && o.armedTrack < (int) o.song.tracks.size() && laneCountOf(o.song.tracks[(size_t) o.armedTrack]) < 16) o.timeline.onAddLane(o.armedTrack); break;
        case 21: o.openInstrumentPicker(o.armedTrack); return;   // picker takes focus itself
        case 22: o.openEffectPicker(o.armedTrack); return;
        case 24: o.timeline.startRename(o.armedTrack); return;
        case 25: o.openInstrumentPluginWindow(o.armedTrack); return;
        case 23: o.setArmedTrack((o.armedTrack + 1) % (int) o.song.tracks.size()); break;
        case 30: o.togglePlay(); break;
        case 31: o.toggleRecord(); break;
        case 32: case 35:
        {
            double first = 0.0, last = 0.0; bool any = false;
            for (const auto& cl : o.song.tracks[(size_t) o.armedTrack].clips)
            { first = any ? juce::jmin(first, cl.start) : cl.start; last = juce::jmax(last, cl.start + cl.length); any = true; }
            o.seek(id == 32 ? first : last);
            o.timeline.scrollToPlayhead();
            break;
        }
        case 36: o.timeline.scrollToPlayhead(); break;
        case 33: o.sequencer.setMetronome(!o.sequencer.isMetronomeOn()); break;
        case 34: o.countIn = !o.countIn; break;
        case 194: o.colourPerTrack = !o.colourPerTrack; o.refreshAutoColours(); o.timeline.repaint(); o.mixer.repaint(); o.repaint(); break;
        case 38: o.toggleLoop(); break;
        case 37: o.quantizeRec = !o.quantizeRec; o.updateQuantizeButton(); break;
        case 80: case 81: case 82: case 83:
        {
            static const double speedSteps[] = { 2.0, 1.0, 0.5, 0.25 };
            o.sequencer.setClickStep(speedSteps[id - 80]);
            break;
        }
        case 60: case 61: case 62: case 63: o.quantizeIndex = id - 60; o.quantizeRec = true; o.updateQuantizeButton(); break;
        case 70: o.toggleChordMode(); break;
        case 42: o.toggleMixer(); break;
        case 902: o.reconnectLaunchkey(); return;
        case 900: o.toggleInspiration(false); return;
        case 906: o.toggleInspiration(true); return;
        case 904: o.editBeatClip(o.timeline.selectedClipTrack, o.timeline.selectedClip); return;
        case 905: o.addSelectionToMelodies(true); return;
        case 903: o.openBeatBuilder(); return;
        case 901: o.addSelectionToMelodies(); return;
        case 46: if (o.stepsOpen) o.closeSteps(); else o.openSteps(); break;
        case 43: o.timeline.zoomBy(1.25); break;
        case 44: o.timeline.zoomBy(0.8); break;
        case 45: o.timeline.zoomBy(0.0); break;
    }
    o.grabKeyboardFocus();
}
