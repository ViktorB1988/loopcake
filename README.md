# Loopcake

A minimalist, controller-centric MIDI DAW for Windows, built with JUCE (C++). Plug in a MIDI keyboard or groovebox, hit record, and loop.

## Features

- Linear timeline with piano-roll note editing, fixed tempo, 4/4
- Built-in synth, electric piano and drum machine, plus VST3 instrument hosting
- Per-track insert effects (delay, reverb, chorus, distortion, compressor, VST3 effects)
- Mixer with per-track volume/pan/mute, level meters and a master fader
- Record with count-in, metronome and optional quantize; loop, cut, trim, copy and paste clips
- MIDI learn with per-device mappings
- WAV and MIDI export
- WASAPI and ASIO audio devices; undo for everything; autosave and last-project restore

See [SPEC.md](SPEC.md) for the design decisions and [design.html](design.html) for the UI design notes.

## Requirements

- Windows 10 or 11
- Visual Studio 2022 (or the Build Tools) with the "Desktop development with C++" workload
- [CMake](https://cmake.org/download/) 3.22 or newer
- Git and an internet connection for the first configure (JUCE 8.0.12 is fetched automatically)

## Build

```powershell
cmake -S . -B build
cmake --build build --config Release
```

The executable is `build\CustomDAW_artefacts\Release\Loopcake.exe`. Use `--config Debug` for a debug build. The CMake target is still named `CustomDAW`.

## Audio setup

Loopcake uses WASAPI by default. For low latency choose an ASIO driver under File > Audio settings (e.g. your interface's driver or ASIO4ALL); ASIO support is compiled in but needs a driver installed.

## Plugins

VST3 plugins are scanned from the standard folders (`C:\Program Files\Common Files\VST3`) at startup. Use File > Scan for VST3 plugins, or Full rescan if a plugin is misbehaving. Free options to start with: Helm, Surge XT, Vital.

## Settings and data

Stored in `%APPDATA%\CustomDAW\`: settings, audio and MIDI device choices, MIDI mappings, plugin cache and the autosave of your current project.

## Keyboard shortcuts

| Key | Action |
|---|---|
| Space | Play / stop |
| R | Record |
| M | Metronome |
| T | Add track |
| Tab, Up / Down | Next / previous track |
| I | Change instrument |
| E | Effects of the active track |
| X | Mixer |
| Enter | Piano roll |
| L | Loop clip |
| S, D, Del | Split, copy, delete clip |
| Home / End | Start / end of the active track |
| J | Show the playhead |
| + / - / 0 | Zoom in / out / reset |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| Ctrl+S / O / N | Save / open / new |

## License

GPLv3, see [LICENSE](LICENSE). JUCE is used under its AGPLv3/GPLv3 terms; the VST3 SDK is used under its GPLv3 option, and "VST" is a trademark of Steinberg Media Technologies GmbH.
