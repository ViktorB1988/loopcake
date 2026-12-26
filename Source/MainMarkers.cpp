// Section markers and "repeat section" (the song logic lives in SongEdit.h)
#include "MainComponent.h"
#include "MainCommon.h"
#include "../engine/SongEdit.h"

namespace
{
    // Asks for a marker name; calls `done` with the text when confirmed.
    void askMarkerName(juce::Component::SafePointer<juce::Component> owner, const juce::String& initial, std::function<void(juce::String)> done)
    {
        auto* w = new juce::AlertWindow("Section marker", "Name of the section:", juce::MessageBoxIconType::NoIcon, owner.getComponent());
        w->addTextEditor("name", initial);
        w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
        w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        FlatLook::compactAlert(*w, "Name of the section:");
        w->enterModalState(true, juce::ModalCallbackFunction::create([w, done = std::move(done)](int r)
        {
            if (r == 1)
            {
                auto name = w->getTextEditorContents("name").trim().substring(0, 40);
                if (name.isNotEmpty())
                    done(name);
            }
        }), true);
    }
}

void MainComponent::addMarkerAt(double beat)
{
    if (tracksLocked())
        return;
    const double snapped = SongEdit::snapMarker(beat);
    juce::String initial = "Section " + juce::String((int) song.markers.size() + 1);
    for (const auto& m : song.markers)
        if (m.beat == snapped)
            initial = juce::String::fromUTF8(m.name.c_str());   // there is one already: this renames it
    if ((int) song.markers.size() >= maxMarkers && initial.startsWith("Section ") && std::none_of(song.markers.begin(), song.markers.end(), [&](const Marker& m) { return m.beat == snapped; }))
        return;
    askMarkerName(this, initial, [this, snapped](juce::String name)
    {
        if (SongEdit::addMarker(song, snapped, name.toStdString()) >= 0)
        {
            publishSong();
            timeline.repaint();
        }
    });
}

void MainComponent::moveMarker(int i, double beat)
{
    if (tracksLocked() || SongEdit::moveMarker(song, i, beat) < 0)
        return;
    publishSong();
    timeline.repaint();
}

void MainComponent::renameMarker(int i)
{
    if (tracksLocked() || i < 0 || i >= (int) song.markers.size())
        return;
    askMarkerName(this, juce::String::fromUTF8(song.markers[(size_t) i].name.c_str()), [this, i](juce::String name)
    {
        if (SongEdit::renameMarker(song, i, name.toStdString()))
        {
            publishSong();
            timeline.repaint();
        }
    });
}

void MainComponent::deleteMarker(int i)
{
    if (tracksLocked() || !SongEdit::deleteMarker(song, i))
        return;
    publishSong();
    timeline.repaint();
}

// Repeats the section that starts at marker i (it lasts until the next marker, or the end of the last clip).
void MainComponent::repeatSectionOfMarker(int i, int times)
{
    if (tracksLocked() || i < 0 || i >= (int) song.markers.size())
        return;
    double a = 0.0, b = 0.0;
    if (!SongEdit::sectionAt(song, song.markers[(size_t) i].beat, a, b))
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Repeat section",
                                               "This section is empty. Put the next marker at least one beat later, or add clips after this one.");
        return;
    }
    if (pianoRollOpen)
        closePianoRoll();   // clips are renumbered
    if (!SongEdit::repeatSection(song, a, b, times))
        return;
    timeline.selectedClip = -1;
    timeline.extraSel.clear();
    publishSong();
    timeline.repaint();
}

void MainComponent::repeatSectionAtPlayhead(int times)
{
    const double head = sequencer.getPositionBeats();
    double a = 0.0, b = 0.0;
    int marker = -1;
    if (!SongEdit::sectionAt(song, head, a, b, &marker))
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Repeat section",
                                               "Add a section marker first (K): a section runs from one marker to the next.");
        return;
    }
    repeatSectionOfMarker(marker, times);
}
