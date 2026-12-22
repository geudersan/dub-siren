# Dub Siren

A dub siren instrument and a dub echo effect, as VST3 plug-ins for Windows.

- **Dub Siren**: an instrument played from MIDI notes, the on-screen mandala, or automation.
- **Dub Siren FX**: an audio effect. The track passes through, and its audio can be sent into the tape echo and spring reverb, with the siren on top.

Controls: pitch, LFO speed, depth and shape, a pitch drop on release, tape echo with tempo sync, feedback past 100% and a Kill button, a resonant filter, spring reverb, seven built-in presets, and your own named presets saved in Documents\Dub Siren\Presets. Right-clicking a control opens the DAW's menu for that parameter.

## Download

Get `DubSiren-Windows-VST3.zip` from [Releases](../../releases). [INSTALL.txt](INSTALL.txt) explains where to put the files.

## Build

You need CMake 3.22 or newer and Visual Studio 2022 or 2026. The WebView2 SDK must be installed from NuGet first (see `.github/workflows/build.yml`).

```
cmake -B build -A x64
cmake --build build --config Release --target DubSiren_VST3 DubSirenFX_VST3
```

JUCE 8 is downloaded automatically. Each push to `main` builds and tests the plug-ins on GitHub Actions and publishes the release for the version set in `CMakeLists.txt`.

Add `-DDUBSIREN_TESTS=ON` to build `EngineTest` (renders the sound engine offline and checks levels) and `HostTest` (loads the VST3s like a DAW does).

## Layout

- `Source/SirenEngine.h`: the sound engine, ported from the Web Audio version
- `Source/PluginProcessor.*`: parameters, MIDI, tempo sync, saving
- `Source/PluginEditor.*` and `ui/index.html`: the window, a web view linked to the parameters
- `tests/`: offline engine test and VST3 host test

## Licence

The code is licensed under the AGPL-3.0, as JUCE requires for free use. The fonts are Barlow and Berkshire Swash, under the SIL Open Font License (see `ui/fonts`). The mandala artwork in `ui/` (`mandala.webp`, `octo.webp`) is not covered by the code licence; all rights stay with its creator.
