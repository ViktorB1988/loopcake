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
    const auto base = currentFile != juce::File() ? currentFile.getFileNameWithoutExtension() : juce::String("Untitled");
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
                             if (!writeMidiFile(f))
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Export MIDI", "Could not write " + f.getFullPathName());
                         });
}

void MainComponent::exportWav()
{
    if (songEndBeat() <= 0.0)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Export WAV", "There is nothing to export yet. Record or draw some notes first.");
        return;
    }
    const auto base = currentFile != juce::File() ? currentFile.getFileNameWithoutExtension() : juce::String("Untitled");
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
                             juce::MouseCursor::showWaitCursor();
                             const bool ok = renderWavFile(f);
                             juce::MouseCursor::hideWaitCursor();
                             juce::AlertWindow::showMessageBoxAsync(ok ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon,
                                                                    "Export WAV", ok ? "Exported to " + f.getFullPathName() : "Could not write " + f.getFullPathName());
                         });
}
