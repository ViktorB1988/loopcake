# Loopcake – Spec v0.1 (formerly "Custom DAW")

Minimal, controller-first MIDI DAW for the M-Wave FM1 (later another mini MIDI keyboard).

## Tech
- Windows only, C++ with JUCE
- VST3 hosting (instruments and effects) plus built-in instruments

## Core workflow
- MIDI only: no audio tracks, no audio recording
- Linear timeline arrangement
- Classic recording: arm track, record against metronome, stop
- Piano roll for note editing (select, move, resize, quantize must be non-fiddly)
- Fixed tempo, 4/4 only
- Opens last project on launch
- No automation in v1 (design so it can be added later)

## Control (FM1: keys, knobs, transport buttons, pitch/mod)
- Controller-centric: transport and navigation work from the FM1
- Knobs: control parameters of the selected track's instrument; navigation (scroll, zoom, playhead, track select)
- Instrument/effect selection through a searchable (type-to-filter) list

## Sound
- Built-in: subtractive synth, drum machine, simple piano/electric piano
- VST3 instruments hosted per track
- Mixer: per-track volume, pan, VST insert effect chain; one master out

## Export
- Render to WAV
- Export MIDI file

## UI
- Dark, minimal, flat
- Avoid: many menus and windows, slow startup and clutter, fiddly editing

## Added decisions
- MIDI mapping: MIDI learn that saves into a per-device profile (second keyboard = another profile)
- Quantize: switchable auto-quantize on record, plus quantize-afterwards on selected notes; grid snap in piano roll
- Clips: one clip per recording; move, copy, split, loop (linked copies maybe later)
- Saving: manual save plus autosave backup
- Audio driver: ASIO and WASAPI, selectable in a small settings screen

## Open questions
- Undo/redo depth, snap/grid defaults
- Project file format
