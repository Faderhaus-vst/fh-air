# FH Air

A dynamic exciter for vocals (VST3 effect) by Faderhaus: two big knobs add presence and air, more on quiet material and less on loud passages, so voices open up without turning harsh.

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/Z6C22C3YPM)

![FH Air](docs/screenshot.png)

Part of [Faderhaus](https://github.com/Faderhaus-vst/faderhaus), the free open-source plugin suite.

## What it does

- **Presence** lifts the upper mids from about 2.9 kHz, **Air** lifts the highs from about 9 kHz. Both run in parallel to the dry signal.
- **Level-dependent**: the quieter the input, the more sheen it gets. Loud, dense mixes get less, so the top end stays smooth.
- **Link** moves Presence and Air together.
- **Smooth** holds back sibilants and cymbals that already stick out.
- **Silk** adds generated harmonics on top of the clean lift.
- **Fine controls**: Presence frequency, Air frequency, Mix and Output in the bottom bar; Input, Auto Gain and Delta (hear only what is added) in the gear menu or by right-clicking the panel.
- Starts neutral: with both knobs at 0 the signal passes unchanged. Zero latency.
- Factory presets for vocals, mix and mastering.

English by default, German can be set in the Faderhaus app.

## Build

Requirements: Windows 10/11, Visual Studio 2022 (Desktop development with C++), CMake 3.22 or newer, Git.

```
git clone --recursive https://github.com/Faderhaus-vst/fh-air.git
cd fh-air
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```

`PbAirTest` measures the DSP, `PbAirEditorTest` drags the knobs and saves and restores the state, `PbAirHostTest <FH Air.vst3>` loads the built plugin like a DAW. On Linux, JUCE needs `linux/patches/juce-9.0.5.patch` from Faderhaus-vst/faderhaus.

## License

FH Air is licensed under the [GNU Affero General Public License v3.0](LICENSE).

Third-party code: [JUCE](https://github.com/juce-framework/JUCE) (AGPLv3 / commercial dual licence) as a git submodule in `libs/JUCE`; JUCE bundles the Steinberg VST3 SDK (MIT).
Fonts: Syne and Source Sans 3 (SIL Open Font License, see `Resources/fonts` and `design/fonts`).

**Deutsch:** Dynamischer Exciter für Gesang: zwei große Regler für Präsenz und Air, leise Stellen bekommen mehr Glanz als laute.
