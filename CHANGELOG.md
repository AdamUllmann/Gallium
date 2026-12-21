# Changelog

What changed in each release of Gallium. Add to "Unreleased" as you go;
when you release, rename it to the new version (docs/dev/RELEASING.md). The
release workflow puts that version's section on the release page.

## Unreleased

- Nine new instruments: One Key Song (hold one key for a whole track),
  Concert Grand (a sampled grand piano), Suitcase Keys, 80s FM Piano,
  Tonewheel Organ (drawbars and a rotating speaker), Tape Flute (real flute
  recordings), Synth Brass, Kalimba and Acid Line.
- The Sampler can play samples built into Gallium (Load… → Built in): a
  grand piano and a flute so far. Patches save the sample's name, so they
  work on any computer. Credits and licences are in
  Resources/Samples/CREDITS.md.
- Fix: a Delay node that isn't in a feedback loop could run up to one audio
  buffer late, by an amount that changed with the host's buffer size, when
  a loop elsewhere in the patch (inside a reverb, say) needed resolving.
  Patches with such a delay now play it on time.
- Seven new instruments in the patch browser: Tine Keys (an FM electric
  piano), Velvet Strings (a string machine), Cathedral Choir (voices from
  vowel formants), Crystal Bells (FM bells), Neon Pluck (a future-bass
  chord pluck), Ladder Bass (an analog bass) and Boom 808. Each has six
  macros, and they're described in demos/README.md.
- The effect browser has a search box, like the patch browser's: type to
  filter by name, description or kind, Up and Down to move, Return to add.
- Simplify nodes when zoomed out (Settings > Navigation): turn it off to
  keep every node's controls showing at any zoom.
- The percentage beside each macro knob now changes as the macro does
  (turning it, automation, a pedal's knob on the board), instead of only
  when the view was redrawn.
- Envelope: the Attack, Decay and Release sliders give most of their
  length to 0 to 2 s, where most envelopes are, so a small move no longer
  jumps to several seconds. Existing patches sound the same.
- Hold Shift while dragging any slider on a node for fine steps.
- Trackpads: two fingers move around the canvas and a mouse wheel still
  zooms (Settings > Navigation > Scroll wheel), and pinching zooms.
- Built-in effects: Drive, Bit Mangler, Filter, Chorus, Flanger, Tremolo,
  Tape Delay, Reverb, Compressor, Master Chain and Stereo Width. Each is a
  subgraph with Left and Right in and out and its controls as knobs, so
  you can open it and see how it works. Adding one copies it into the
  patch; adding it again links to that copy.
- Add Effect Before Output (right-click the canvas): puts an effect just
  before Audio Out with no patching, after any effects already there.
  Subgraphs > Built-in effects places one where you clicked instead.
- Board view, beside Graph and Text: the effects before Audio Out as a
  row of pedals, each with its knobs and a footswitch. Add, remove,
  bypass and drag them into a new order; right-click a knob to add it to
  the macro bar, where your DAW can automate it. It's a view of the
  graph, so every change shows in the Graph view and undoes in one step.
- Bypass on subgraph nodes: the sound passes straight through, with a
  short crossfade. Saved with the patch, so patches saved by this version
  open in this version or later (0.1.0 says to update).
- Gallium FX opens on the board, and its new patches start as Audio In
  wired to Audio Out instead of the starter synth.
- Importing a graph file that's already in the patch links to it instead
  of adding a second copy.
- Hyper Supersaw: the Attack macro now slows the filter's sweep as well
  as the volume, so a long attack swells in everywhere instead of starting
  with a bright blip.
- Settings are now grouped into tabs: Appearance, Navigation, Editing,
  Files and About. Reset puts back just the open tab.
- About shows which version of Gallium you have and what it's running in,
  with a button to copy that for a bug report, and links to the manual,
  what's new, the latest version and reporting a bug.
- Interface size (Appearance): draw everything from 75% to 200%. The
  window grows or shrinks with it.
- New patches start with (Editing): the starter synth, an empty patch, or
  a patch of your own, for New and for Gallium newly added to a track.
- Back up your work (Editing): every few minutes, a changed patch is
  backed up to Documents/Gallium/Autosave, where Load can open it.
- Files: choose other folders for your patches, skins and backups, and
  move your files there.
- Patches open with the whole graph in view, and the canvas has zoom
  controls at the bottom right: zoom out and in, the zoom (click for
  100%), and Fit (or press F).
- Clearer wording throughout: menus and buttons in sentence case, plain
  explanations in tooltips, and messages that read as sentences. The text
  view's switch says Text, the Audio Input node is now called Audio In,
  and status messages are easier to see and fade after a few seconds.
- Easier-to-read nodes: one text size for drop-downs and checkboxes,
  larger names above knobs, and values with as many digits as matter
  (440 Hz, 1.20 kHz, 12.5 ms, 1.50 s). Type values in either unit, such as
  1.2k or 1.5 s.
- Less clutter: the x on nodes and macros appears when you point at them
  (or select the node), and Delete or Backspace deletes the selected nodes.
  With no macros, the macro bar is a slim "Add macro" row; each macro shows
  its value beside its knob. Dialogs fit what they say.
- Undo and redo buttons in the toolbar, and an output meter with a clip
  light and a CPU readout.
- Search in the patch browser: type to find a patch in any list.
- Zoomed far out, nodes show as blocks with their names, so a big patch
  reads as a map.
- Fixed: the Visualizer's resize corner didn't follow the mouse while the
  canvas was zoomed.
- Gallium has a logo: an input and an output joined by a cable. It's the
  app and plugin icon, sits at the left of the toolbar (click it for
  About), and heads the About tab.
- The logo can show very faintly behind the canvas: Logo behind canvas
  (Appearance), from Off (the default) to 10%.

## 0.1.0

The first release.

- Node-based instrument (Gallium) and effect (Gallium FX): oscillators,
  filters, envelopes, a sampler, delays, feedback, math and more, wired
  together freely, with any input set by a knob, a cable, MIDI or a macro.
- Polyphonic MIDI with voice stealing, detune for unison stacks, and a
  MIDI-triggered sampler.
- Parts of a patch can play once per note: an Envelope in an Oscillator's
  Volume socket, voice boxes on the canvas, and per-note subgraphs.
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

Known issues:

- The Poly switches still show inside a voice box, where they do nothing.
- The Sampler has no Volume socket, and Volume has no slider.
- A new voice box can land under nodes and hide its header.
- Changing what's in a voice box or a per-note subgraph restarts notes that
  are playing.
- A Sampler playing per note doesn't move its playhead on screen.
