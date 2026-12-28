// MIDI file export and WAV render
#include "MainComponent.h"
#include "MainCommon.h"

double MainComponent::songEndBeat() const
{
    double end = 0.0;
    for (const auto& tr : song.tracks)
        for (const auto& cl : tr.clips)
            end = juce::jmax(end, cl.start + cl.length);
    return end;
}

bool MainComponent::writeMidiFile(const juce::File& f) const
{
    constexpr int ticksPerBeat = 480;
    juce::MidiFile file;
    file.setTicksPerQuarterNote(ticksPerBeat);

    // Track 0: tempo and time signature.
    juce::MidiMessageSequence conductor;
    conductor.addEvent(juce::MidiMessage::tempoMetaEvent((int) std::round(60000000.0 / song.bpm)), 0.0);
    conductor.addEvent(juce::MidiMessage::timeSignatureMetaEvent(song.timeSigNum, song.timeSigDen), 0.0);
    conductor.updateMatchedPairs();
    file.addTrack(conductor);

    for (int t = 0; t < (int) song.tracks.size(); ++t)
    {
        const auto& tr = song.tracks[(size_t) t];
        const int channel = tr.instrument == Instrument::drums ? 10 : 1 + (t % 9);   // channel 10 is the drum channel in General MIDI

        juce::MidiMessageSequence seq;
        seq.addEvent(juce::MidiMessage::textMetaEvent(3, juce::String(tr.name)), 0.0);
        for (const auto& cl : tr.clips)
            forEachClipNote(cl, [&](double start, double length, const Note& n)
            {
                seq.addEvent(juce::MidiMessage::noteOn(channel, n.pitch, n.velocity), std::round(start * ticksPerBeat));
                seq.addEvent(juce::MidiMessage::noteOff(channel, n.pitch), std::round((start + length) * ticksPerBeat));
            });
        seq.updateMatchedPairs();
        file.addTrack(seq);
    }

    f.deleteFile();
    juce::FileOutputStream out(f);
    return out.openedOk() && file.writeTo(out, 1);   // type 1: several tracks played together
}

bool MainComponent::renderWavFile(const juce::File& f)
{
    const double sr = sequencer.getSampleRate();
    const double endBeat = songEndBeat();
    if (endBeat <= 0.0 || sr <= 0.0)
        return false;

    // Render offline with the live engine (so instruments, plugins and effects sound exactly as played):
    // the audio device is detached for the duration, then everything is put back.
    const bool metronomeWas = sequencer.isMetronomeOn();
    const double positionWas = sequencer.getPositionBeats();
    sequencer.setPlaying(false);
    sequencer.setRecording(false);
    deviceManager.removeAudioCallback(&player);
    sequencer.setLoop(false, 0.0, 0.0);   // the whole song, once (the timer puts the loop back)
    sequencer.setMetronome(false);
    sequencer.setCountInEnd(-1.0e9);
    sequencer.setPositionBeats(0.0);
    sequencer.setPlaying(true);

    const double seconds = endBeat * 60.0 / song.bpm + 3.0;   // plus a tail for reverbs, delays and releases
    const juce::int64 total = (juce::int64) (seconds * sr);

    f.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream(f.createOutputStream());
    bool ok = false;
    if (stream != nullptr)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), sr, 2, 24, {}, 0));
        if (writer != nullptr)
        {
            stream.release();   // the writer owns the stream now
            juce::AudioBuffer<float> block(2, 512);
            juce::AudioSourceChannelInfo info(&block, 0, 512);
            ok = true;
            for (juce::int64 done = 0; done < total; done += 512)
            {
                block.clear();
                sequencer.getNextAudioBlock(info);
                for (int c = 0; c < 2; ++c)
                {
                    auto* d = block.getWritePointer(c);
                    for (int i = 0; i < 512; ++i)
                        d[i] = juce::jlimit(-1.0f, 1.0f, d[i]);
                }
                if (!writer->writeFromAudioSampleBuffer(block, 0, 512))
                {
                    ok = false;
                    break;
                }
            }
        }
    }

    sequencer.setPlaying(false);
    sequencer.setPositionBeats(positionWas);
    sequencer.setMetronome(metronomeWas);
    sequencer.setSong(std::make_shared<const Song>(song));   // forces a clean note release
    deviceManager.addAudioCallback(&player);
    return ok;
}

void MainComponent::exportMidi()
{
    if (songEndBeat() <= 0.0)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Export MIDI", "There is nothing to export yet. Record or draw some notes first.");
        return;
    }
    const auto base = baseName();
    chooser = std::make_unique<juce::FileChooser>("Export MIDI file",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(base + ".mid"), "*.mid");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this](const juce::FileChooser& fc)
                         {
                             auto f = fc.getResult();
                             if (f == juce::File())
                                 return;
                             f = f.withFileExtension("mid");
                             runExport("Exporting MIDI...", [this, f] { return writeMidiFile(f); }, [f](bool ok)
                             {
                                 if (!ok)
                                     juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Export MIDI", "Could not write " + f.getFullPathName());
                             });
                         });
}

void MainComponent::exportWav()
{
    endInstrumentTrial();   // (the song is rendered with its own sounds)
    if (songEndBeat() <= 0.0)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Export WAV", "There is nothing to export yet. Record or draw some notes first.");
        return;
    }
    const auto base = baseName();
    chooser = std::make_unique<juce::FileChooser>("Export WAV file",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(base + ".wav"), "*.wav");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this](const juce::FileChooser& fc)
                         {
                             auto f = fc.getResult();
                             if (f == juce::File())
                                 return;
                             f = f.withFileExtension("wav");
                             stopNoteLoop();   // (an export always has everything; here: the render runs on its own thread)
                             runExport("Exporting WAV...", [this, f] { return renderWavFile(f); }, [f](bool ok)
                             {
                                 juce::AlertWindow::showMessageBoxAsync(ok ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon,
                                                                        "Export WAV", ok ? "Exported to " + f.getFullPathName() : "Could not write " + f.getFullPathName());
                             });
                         });
}

// ---- Background export with a waiting popup ----------------------------------------------------------------

namespace
{
    // Dims the window, swallows input and shows a small box with a turning spinner and a text.
    struct BusyOverlay : public juce::Component, private juce::Timer
    {
        explicit BusyOverlay(const juce::String& t) : title(t)
        {
            setWantsKeyboardFocus(true);
            startTimerHz(30);
        }
        void paint(juce::Graphics& g) override
        {
            g.fillAll(juce::Colours::black.withAlpha(0.45f));
            const auto box = juce::Rectangle<float>(280.0f, 140.0f).withCentre(getLocalBounds().toFloat().getCentre());
            g.setColour(Palette::bg.brighter(0.08f));
            g.fillRoundedRectangle(box, 10.0f);
            g.setColour(Palette::dim);
            g.drawRoundedRectangle(box, 10.0f, 1.0f);

            const auto c = juce::Point<float>(box.getCentreX(), box.getY() + 56.0f);
            const float r = 20.0f;
            const float a0 = (float) (juce::Time::getMillisecondCounterHiRes() * 0.006);
            g.setColour(Palette::dim.withAlpha(0.35f));
            g.drawEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f, 4.0f);
            juce::Path arc;
            arc.addCentredArc(c.x, c.y, r, r, 0.0f, a0, a0 + 1.7f, true);
            g.setColour(Palette::accent);
            g.strokePath(arc, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            g.setColour(Palette::text);
            g.setFont(Palette::fs(14.0f));
            g.drawText(title, box.withTrimmedTop(92.0f).toNearestInt(), juce::Justification::centredTop);
        }
        bool keyPressed(const juce::KeyPress&) override { return true; }
        bool keyStateChanged(bool) override { return true; }
        void timerCallback() override { repaint(); }
        juce::String title;
    };

    struct ExportJob : public juce::Thread
    {
        ExportJob(std::function<bool()> w, std::function<void(bool)> d) : juce::Thread("Export"), work(std::move(w)), done(std::move(d)) {}
        ~ExportJob() override { stopThread(120000); }
        void run() override
        {
            const auto t0 = juce::Time::getMillisecondCounter();
            const bool ok = work();
            while (juce::Time::getMillisecondCounter() - t0 < 600 && !threadShouldExit())
                juce::Thread::sleep(20);   // a fast export (MIDI) still shows the popup briefly instead of flashing
            juce::MessageManager::callAsync([this, ok] { if (onFinished) onFinished(ok); });
        }
        std::function<bool()> work;
        std::function<void(bool)> done;
        std::function<void(bool)> onFinished;
    };
}

void MainComponent::runExport(const juce::String& title, std::function<bool()> work, std::function<void(bool)> done)
{
    if (exporting)
        return;
    exporting = true;
    auto overlay = std::make_unique<BusyOverlay>(title);
    addAndMakeVisible(*overlay);
    overlay->setBounds(getLocalBounds());
    overlay->toFront(true);
    overlay->grabKeyboardFocus();
    busyOverlay = std::move(overlay);

    auto job = std::make_unique<ExportJob>(std::move(work), std::move(done));
    auto* raw = job.get();
    raw->onFinished = [this, raw](bool ok)
    {
        auto doneFn = raw->done;
        exporting = false;
        busyOverlay.reset();
        juce::MessageManager::callAsync([this, doneFn, ok]
        {
            exportJob.reset();   // (the thread has finished by now)
            if (doneFn) doneFn(ok);
        });
    };
    exportJob = std::move(job);
    raw->startThread();
}
