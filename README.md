# Gallium

<img src="Resources/Logo/gallium-mark.svg" alt="" width="96" align="right">

[![CI](https://github.com/AdamUllmann/Gallium/actions/workflows/ci.yml/badge.svg)](https://github.com/AdamUllmann/Gallium/actions/workflows/ci.yml)

Gallium is a node-based synthesizer and effect plugin by Ullmann Audio. You
build sounds by wiring nodes together — oscillators, filters, samplers, delays,
math — then play them with MIDI and automate them from your DAW.

![A Gallium patch: two detuned saws through a filter and echo, with macros and a live spectrum](docs/manual/images/overview.png)

- **Modular** — more than a dozen node types, and any input can be set by a knob, a cable, MIDI, or a macro.
- **Playable** — MIDI pitch, polyphonic chords, a MIDI-triggered sampler, an arpeggiator whose patterns you draw, and drums or your own voice to play a synth with.
- **DAW-friendly** — VST3, AU (macOS) and Standalone; up to 32 macros show up as automatable parameters; oscillators and delays sync to the host tempo.
- **Sample-accurate and real-time safe** — notes start on the exact sample, feedback loops are exactly as long as their delay, a patch sounds the same at any buffer size, and the audio thread never allocates or locks. Tested on every change, along with saving and reopening, tail length, CPU cost and [pluginval](https://github.com/Tracktion/pluginval); see [Testing](docs/dev/TESTING.md).
- **Effects** — line up 13 built-in effects like pedals on a board, from a compressor and reverb to pitch correction and a whole guitar amp, and open any of them to see how it's made.
- **Wavetables** — 20 built in, and WAV wavetables made for Serum and other synths work as they are. See one in 3D, move through it with anything, draw your own, or make one from any sound.
- **Warps** — bend any waveform out of shape as it plays: bend, sync, mirror, squeeze and steps, up to four at once, each with its own socket.
- **Unison** — up to 16 copies of every note from one node, detuned and spread across a stereo cable.
- **Quick to patch** — right-click any knob to add an LFO or an envelope, already wired up and set to move it from where it is.
- **Resampling** — record any sound in a patch with a right-click and play the recording instead, as many times over as you like. Or press **Keep that** to go back over what you've just heard, up to an hour of it, and keep any note.
- **Subgraphs** — package part of a patch as a reusable node with its own inputs, outputs and knobs.
- **Plain-text patches** — every patch is JSON you can read, edit, paste or share.
- **Packs** — drop a `.galliumpack` file onto Gallium to add a whole set of patches, or save a folder of your own as one.
- **Skins** — 16 built-in looks, or make and share your own; see [Skins](docs/manual/SKINS.md).

![Inside a subgraph, with the graph explorer on the left](docs/manual/images/subgraph-inside.png)

**[How to use Gallium →](docs/manual/USAGE.md)** New to it? Begin with the
[first steps](docs/manual/USAGE.md#first-steps).

## Download

Get the latest version for Windows, macOS or Linux from the
**[Releases page](https://github.com/AdamUllmann/Gallium/releases)**, and
follow `INSTALL.txt` inside (also [here](docs/manual/install)). Each download has the instrument (Gallium), the
effect (Gallium FX) and a standalone app. See the [changelog](CHANGELOG.md)
for what's new.

Gallium is free. If it's useful to you, you can support it on
**[Ko-fi](https://ko-fi.com/adamullmann)**.

## Building from source

### Dependencies

| Platform | You need |
|---|---|
| All | [CMake](https://cmake.org/) 3.22+ and [Git](https://git-scm.com/) |
| Windows | [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022) with the **Desktop development with C++** workload |
| macOS | Xcode command-line tools (`xcode-select --install`); [Ninja](https://ninja-build.org/) optional |
| Linux | GCC 10+ or Clang 11+, Ninja, and `libasound2-dev libjack-jackd2-dev libx11-dev libxrandr-dev libxinerama-dev libxext-dev libxcursor-dev libfreetype6-dev libfontconfig1-dev libcurl4-openssl-dev` |

[JUCE](https://juce.com/) 8.0.15 is downloaded automatically the first time you build.
The default skin uses the [Inter](https://rsms.me/inter/) typeface (SIL Open Font License), included in `Resources/Fonts`.

### Building

**1. Build**

```sh
# Windows
scripts\build.bat

# macOS / Linux
./scripts/build.sh
```

The first build takes a few minutes while JUCE downloads. The plugins end up
in `build/Gallium_artefacts/Release/`, in `VST3/`, `Standalone/` and, on
macOS, `AU/`.

**2. Install the plugin**

Copy `Gallium.vst3` into your system plugin folder, then rescan plugins in your DAW:

| Platform | VST3 | AU |
|---|---|---|
| Windows | `C:\Program Files\Common Files\VST3` | — |
| macOS | `~/Library/Audio/Plug-Ins/VST3` | `~/Library/Audio/Plug-Ins/Components` |
| Linux | `~/.vst3` | — |

Or add `build/Gallium_artefacts/Release/VST3` to your DAW's plugin search
folders once, and every rebuild is picked up automatically.

To try Gallium without a DAW, run the app in `Standalone/`.

**Build options** — pass these to the build script:

| Option | Effect |
|---|---|
| `-DGALLIUM_BUILD_AS_INSTRUMENT=OFF` | Builds **Gallium FX**, an audio effect, instead of the instrument. Use it to process a track's audio directly. Both can be installed side by side. |
| `-DGALLIUM_COPY_PLUGIN_AFTER_BUILD=ON` | Copies the plugin into the system folder after each build. On Windows this needs an administrator terminal. |
| `-DGALLIUM_BUILD_TOOLS=ON` | Also builds `gallium-render` (plays a patch offline into a WAV file) and the audio tests. See [Testing](docs/dev/TESTING.md). |

## License

Gallium is free to download and use for any music or sound work, including
commercial work, but it isn't open source: the code is published to be read,
and all rights are reserved. See [LICENSE](LICENSE).

Bug reports and ideas are welcome as issues. Code isn't, unless we've talked first:
see [Contributing](CONTRIBUTING.md).

## Documentation

**Using Gallium** ([docs/manual](docs/manual))

- [How to use Gallium](docs/manual/USAGE.md) — every feature, step by step.
- [Skins](docs/manual/SKINS.md) — making, sharing and installing skins, and every setting a skin can change.

**Working on Gallium** ([docs/dev](docs/dev))

- [Testing](docs/dev/TESTING.md) — `scripts/test.sh` / `scripts\test.bat`, offline rendering, and the tests that run in CI.
- [Releasing](docs/dev/RELEASING.md) — making a release, and what's in the downloads.
- [Compatibility](docs/dev/COMPATIBILITY.md) — what must never change once released, and how to change the rest safely.
- [Development notes](docs/dev/NOTES_BY_CLAUDE.md) — how the code works internally.
