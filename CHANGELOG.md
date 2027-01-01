# Changelog

What changed in each release of Gallium. Add to "Unreleased" as you go;
when you release, rename it to the new version (docs/dev/RELEASING.md). The
release workflow puts that version's section on the release page.

## Unreleased

## 0.1.5

Play wavetables, make one note sound like many with Unison, and set any knob moving
with a right-click. Your songs also keep their own copies of the samples they play.

**New**

- Wavetables: an Oscillator can play a whole row of waveforms and move through
  them, blending from one to the next or jumping. Twenty come with Gallium, and
  WAV wavetables made for Serum and other synths work as they are. See one in 3D,
  change any wave in it, draw your own, or make one from any sound. Tutorial 12
  shows how they work.
- Unison: tick it on an Oscillator and each note plays as up to 16 copies of itself,
  detuned and spread across the stereo field. Set how many, how far apart in pitch,
  how wide, and stack some of them an octave away. The waveform's picture shows the
  copies behind it, moving as you change them. It works with wavetables, FM and
  chords.
- Warps: click + Warp on an Oscillator to bend its wave out of shape: Bend, Sync,
  Mirror, Squeeze or Steps. Up to four, one after another, each with a knob and a
  socket. They work on every waveform and don't alias.
- Right-click any knob and choose Add LFO or Add envelope, and it's added, wired up
  and set to move the knob around where you had it. Do it again to add another. Or
  drop a cable straight on a knob. Show socket, in the same menu, gives one of
  Unison's knobs a socket before there's anything to put in it.
- Let go of a new cable in empty space to add a node there, already plugged in.
- Cables can carry stereo, so one takes both sides of a sound through a filter or an
  effect. A Sampler and an Audio In have a Stereo output for this.
- A Range can take 0 to 1 as well as −1 to 1, and an LFO can go the whole way from −1
  to 1.
- Your samples are safe. A song keeps a copy of every sample it plays inside your
  DAW's project, so moving or deleting a file can't silence it. Saving a patch
  copies its samples to your Sounds folder, `Documents/Gallium/Sounds`, and the
  patch just names them, so it's still something you can read and write by hand.
- A Sampler says when its file is missing, in red. Click that to find it,
  and any others from the same folder come back with it.
- Save ▸ Save one file to share puts a patch and all its sounds in one file.
  Whoever you send it to drops it on Gallium to open it.
- Load lists everything in your Sounds folder.
- Poly plays up to 32 notes at once, on an Oscillator or a Sampler. Set how many
  beside it. Patches you've already made go on playing 8.
- 32 macros instead of 16, all of which your DAW can automate.
- A switch on every node turns it off and on again without a click, to hear what it
  does. Effects let the sound straight through, and anything that makes sound is
  silent. Right-click to switch several at once.
- Play a MIDI In's keys with the mouse. Hold keeps them down, for a chord while you
  turn knobs.
- On Linux, Gallium plays MP3 files.
- Gallium tells you when there's a new version, with a line at the top of its
  window. It looks once a week and never installs anything. You can turn it off in
  Settings ▸ About.

**Changed**

- Every node has a new layout: a line for each setting, with its socket, its name, its
  number and a knob. Drag the number, or type one. The nodes with knobs are all the
  same width, so they line up. Patches you've already made get room for that when you
  open them, and sound the same.
- Saving a patch turns any recordings in it into WAV files in your Sounds folder,
  instead of storing them inside the patch.
- Patches saved with samples, recordings, wavetables or anything else that's new here
  need Gallium 0.1.5. Older ones say so.
- Gallium says why there's no sound when cables go round in a loop, and when one got
  so loud that it was silenced.
- The Text view writes 0.7 as 0.7, not 0.699999988079071, and if something in it is
  typed wrong, takes you to the line.
- Gallium's maker is now called Ullmann Audio. If your DAW sorts plugins by
  maker, look for it there instead of under Adam Ullmann. Your projects open
  as before.

**Fixed**

- Adding an Arpeggiator, or anything else that's wired in as it's added, could crash
  Gallium if something was playing.
- Deleting a subgraph that was being recorded could crash Gallium too.
- So could deleting a macro while its Link button was lit, and then clicking a knob.
- A damaged sound file can't freeze Gallium any more.
- A new patch's Envelope sets the Oscillator's volume again, so notes fade out. In
  0.1.4 it was plugged into Start Phase, and they stopped dead.
- A waveform built from harmonics stays as you made it. With several of them
  turned up high, it was cut off flat when the patch was next opened, which
  changed how it sounded.
- Setting something back to normal in a voice box reaches its notes, an Envelope's
  curves for one. They kept the old setting until the patch was opened again.
- A voice box inside a subgraph is saved with the patch. It used to be gone when
  the patch was next opened.
- Pitch Correction tells your DAW that it's 30 ms late, so a tuned voice stays on
  the beat. One that's already in a song stays as it is, so nothing in it moves:
  take it out and add it again if you want this.
- A cable let go near two sockets goes into the nearer one, and never into one that's
  behind another node.
- Editing a patch no longer interrupts an Audio to MIDI that's listening.

## 0.1.4

Record your own sounds and play them back, push oscillators with FM, play a synth
with a drum loop or your voice, and tune a singer, or have Gallium do the singing.

**New**

- Resample: right-click any sound to record it and play the recording instead,
  then do it again. Change what's behind it, and it's recorded again by itself.
  Tutorial 11 plays a note backwards with it, and the new Resampled Growl shows
  how far it can go.
- Keep that: a button that goes back over what you've just heard, from 30 seconds
  to an hour. Pick any note of it to make a Sampler, or drag it out as a WAV.
- FM: every Oscillator has a Phase (FM) socket. Wire another Oscillator into it
  for growling basses, bells and electric pianos that stay in tune however far
  you push them. The new FM Growl patch shows it.
- Audio to MIDI: a node that turns sound into notes. The kick in a drum loop can
  play a bass, or you can hum a line and have a synth play it, kept in a key if
  you like. Tutorial 10 shows how.
- Pitch Correction: an effect that tunes a voice to the song's key, from a light
  touch to the hard, robotic sound.
- Singer: an instrument that sings real words, in chords too. The lowest keys
  choose the sound, vowels and consonants, and the rest sing it.
- A Sampler has a Root note: the key that plays its sound as it is. Set it to the
  note your sample is of, and every key is in tune.

**Changed**

- An Oscillator's old Phase is now called Start Phase, and its socket shows when
  Poly is on. Your patches are updated when they open.

**Fixed**

- Opening a project could crash in a DAW that loads its plugins in the background.
- Scrolling the canvas, the board or the macro bar no longer stops when the
  pointer reaches a number or a comment.
- An LFO on an Arpeggiator's Rate can be in the voice box the Arpeggiator plays.
  Gallium took that for a loop and muted the patch.
- A Sampler with a Speed below 0 and Loop off was silent. It now plays from its
  End back to its Start.

## 0.1.3

Update if you use the built-in Tape Delay: a loud sound could make it blow up
(see Fixed).

**New**

- Guitar Amp: a whole amplifier for a guitar plugged straight in, with a noise
  gate, preamp, power amp, tone controls and miked cabinet. It takes its place
  on the board among the pedals, with its knobs in two rows like the real thing.
  The new Guitar Rig patch shows it with a drive, chorus, echo and reverb.
- Shaper: a distortion node with four curves (Soft, Tube, Hard and Fold), from
  a little warmth to fuzz, without digital harshness.

**Improved**

- The Filter's curve moves with whatever moves the filter: a macro, an envelope,
  an LFO. It's also exact now, and you can drag its dot to set Cutoff and
  Resonance.
- A slider with a cable plugged into its input follows the signal.
- A knob on the board that's on a macro turns the macro, instead of being
  greyed out.
- Right-click a node to cut, copy, duplicate or delete it, or take off its
  cables. Ctrl+X, Ctrl+D and Ctrl+A work too.
- Pasted nodes keep the arrangement they were copied in, along with their voice
  box and the macros that turn them.
- Double-click any slider or knob to put it back to its default.
- Double-click the canvas to add a node, as right-clicking does. A new patch
  says so.
- Gallium FX's patch browser opens on the effects.
- After adding effects on the board, the Graph view shows the whole patch.
- Values read shorter while you drag: 563 Hz, not 562.97 Hz.
- Applying text in the Text view keeps every node where you put it.
- Searching for a patch by its name puts it first, so Enter loads it.
- A patch goes by the name you save it under, instead of staying "Main".
- More macros than fit the window: the macro bar scrolls sideways.
- Zoomed out, a Math node says which operation it does, and a comment shows its
  words.
- The toolbar fits narrow windows and large interface sizes.
- The points you drag on a node's graph have an outline, so you can see them on
  light skins.
- Toolbar buttons that are on, and a subgraph's Open button, are easy to read in
  every skin.

**Fixed**

- The built-in Tape Delay could run away when the sound going in was loud: a
  deafening noise that went on until you reloaded the patch. It can't any more,
  and otherwise sounds the same. A patch you made before still has its own copy
  of the old one: delete it and add Tape Delay again.
- A feedback loop that runs away, in any patch, is silenced and starts again.
- Clearing the patch browser's search could crash Gallium.
- Zoomed out, dragging a node could turn a control hidden inside it.
- The board scrolls with the pointer anywhere on it, not only over a pedal.
- Scrolling to zoom or pan turned any slider under the pointer. Now it always
  moves the canvas.
- Undoing a patch you loaded could leave the canvas looking empty, with the
  patch out of view.
- Applying text in the Text view no longer takes nodes out of their voice boxes,
  which stopped a patch playing chords, or changes which macro each of your
  DAW's automation lanes turns. Leaving it with changes you haven't applied asks
  first.

## 0.1.2

**New**

- Arpeggiator: a node that plays the chord you hold as a pattern, in time with
  your DAW. Draw the steps on a grid, with long notes, chords and velocity, or
  pick a shape like Up or Random. Rate, gate, swing, octaves and density (how
  many of the steps play) can be driven by macros. The new tutorial 9 shows how
  it works.
- Packs: drop a `.galliumpack` file onto Gallium to add a whole set of patches,
  which get their own list in the patch browser. Any folder of patches can be
  saved as one, samples included.
- Tempo-synced Oscillators, Delays and Randoms can run at any length, not only
  the ones on the slider: type 5/16 or 7/8 into the box for rhythms that don't
  fit the bar.

**Improved**

- A macro can turn any input, not just a slider: click **Link**, then a number
  such as Math's A or B, a knob or a socket. Or right-click any input to link
  it, type the range, or take it off its macro.
- Patches use about a fifth less CPU, some of them 40% less. Nodes no longer
  redo work when nothing has moved, and notes that aren't sounding cost next
  to nothing.

**Changed**

- Concert Grand is a different piano, from recordings in the public domain, so
  there's nobody to credit in your music. Projects that used the old one play
  the same notes on the new one.

**Fixed**

- A slider taken off its macro showed one value but used another. It now keeps
  the value it had, and so does everything a deleted macro turned.
- Zooming far out on a big patch made the canvas lag, even with simplified
  nodes. It redrew all the time; now it redraws only what changes, about ten
  times faster. The editor also works far less while you aren't touching it.
- Clicks when a note is repeated while it still sounds, or when more notes
  play than there are voices. For a voice box in a patch you've already made,
  tick "A repeated note gets a new voice" in the box's menu.
- A Sampler on Poly with Loop off repeated a short sample for as long as you
  held the key.
- Closing a menu by pressing on a node and moving the mouse could throw the
  selected nodes far out of view.
- Clicking an Oscillator's wave picture a second time closes its editor.
- Number boxes and comments kept their old colours after a skin change.
- Dark Matter's chords played only the newest note's voices; now every note has
  its own.

## 0.1.1

**New**

- 20 new instrument patches, including a sampled grand piano, an organ with
  a rotating speaker, and one that plays a whole song from a single held key.
- Built-in effects (Drive, Chorus, Reverb, Tape Delay and more), added
  from the canvas or the new Board view, where the effects before Audio Out
  sit in a row like pedals. Subgraph nodes can be bypassed. Gallium FX
  opens on the board.
- Comment nodes: notes on the canvas, to explain what a part does or why.
- Tutorials: eight small patches in their own section of the patch browser,
  explained step by step with comments.
- The Sampler can play samples built into Gallium, so patches using them
  work on any computer.
- Search in the patch and effect browsers.
- Settings in tabs, with interface size (75 to 200%), what new patches
  start with, automatic backups, folder choices, and an About tab.
- Undo and redo buttons, an output meter with a clip light, and CPU use in
  the toolbar.
- A logo, used as the app and plugin icon.

**Improved**

- Trackpads: two fingers pan, pinch zooms; a mouse wheel still zooms.
- Envelope times are easier to set in the 0 to 2 second range, and Shift
  gives fine steps on any node slider.
- The Sampler has a Volume socket and slider, and can start playing when the
  patch opens (Play on load).
- The Constant's slider fits its value (0 to 1 to start with), so small
  numbers can be dragged.
- The canvas opens patches framed, has zoom controls, and simplifies nodes
  when zoomed far out (can be turned off in Settings).
- Math nodes, and the Oscillator's Volume, show the number an input uses when
  nothing is wired into it, and you can change it there.
- The demo patches and built-in effects are easier to follow: no nodes that do
  nothing, and cables no longer run behind nodes.
- Clearer wording, easier-to-read nodes, and less clutter.

**Fixed**

- Macro percentages now follow the macro as it changes.
- A sound multiplied by a Constant node could be cut off by the host as soon
  as its input stopped.
- A Delay could play up to one buffer late, depending on the host's buffer
  size, when the patch had a feedback loop somewhere else.
- The Visualizer's resize corner now follows the mouse.
- Loading a patch while one with macros was playing could crash, or set the
  new patch's macros to 0.
- A Sampler playing per note now shows a moving playhead for each note.
- A tempo-synced Oscillator or Delay could switch to a different note length
  when a project was opened at another tempo.

Known issues:

- The canvas can lag when zoomed far out on big patches.
- The Poly switches still show inside a voice box, where they do nothing.
- A new voice box can land under nodes and hide its header.
- Changing what's in a voice box or a per-note subgraph restarts notes that
  are playing.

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
