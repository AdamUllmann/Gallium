# Changelog

What changed in each release of Gallium. Add to "Unreleased" as you go;
when you release, rename it to the new version (docs/dev/RELEASING.md). The
release workflow puts that version's section on the release page.

## Unreleased

## 0.1.0

The first release.

- Node-based instrument (Gallium) and effect (Gallium FX): oscillators,
  filters, envelopes, a sampler, delays, feedback, math and more, wired
  together freely, with any input set by a knob, a cable, MIDI or a macro.
- Polyphonic MIDI with voice stealing, detune for unison stacks, and a
  MIDI-triggered sampler.
- Up to 16 macros as automatable host parameters; oscillators and delays
  sync to the host tempo.
- Subgraphs: part of a patch packaged as a reusable node with its own
  inputs, outputs and knobs.
- Patches are plain JSON; a library of demo instruments and effects is
  built in.
- Five built-in skins, and custom skins.
- Sample-accurate: notes start on the exact sample, and a patch sounds the
  same at any buffer size.
- Real-time safe: the audio thread never allocates, frees or locks.
- Reports its tail length to hosts, so reverbs and echoes aren't cut off.
- VST3 and standalone on Windows, macOS and Linux; AU on macOS.
