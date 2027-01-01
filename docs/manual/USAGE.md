# How to use Gallium

Gallium plays whatever patch is on its canvas. A patch is a set of nodes
connected by cables, ending at an **Audio Out** node. This page walks
through everything you can do with one.

- [First steps](#first-steps)
- [The editor](#the-editor)
- [Building a patch](#building-a-patch)
- [Setting inputs](#setting-inputs)
- [Moving a knob](#moving-a-knob)
- [Nodes](#nodes)
- [Wavetables](#wavetables)
- [Warps](#warps)
- [Unison](#unison)
- [Playing with MIDI](#playing-with-midi)
- [Arpeggiator](#arpeggiator)
- [Audio to MIDI](#audio-to-midi)
- [Playing once per note](#playing-once-per-note)
- [Getting audio in](#getting-audio-in)
- [Effects and the board](#effects-and-the-board)
- [Macros and DAW automation](#macros-and-daw-automation)
- [Tempo sync](#tempo-sync)
- [Random](#random)
- [Sampler](#sampler)
- [Resampling](#resampling)
- [Visualizer](#visualizer)
- [Feedback loops](#feedback-loops)
- [Text view](#text-view)
- [Saving and loading](#saving-and-loading)
- [Subgraphs](#subgraphs)
- [Settings](#settings)
- [Skins](#skins)

## First steps

1. **Play something.** Put Gallium on an instrument track and play a few notes:
   it starts with a small synth. Then click **Patches** and click through the
   **Instruments**, playing each one. The knobs along the top shape its sound.
2. **Change something.** Everything you see can be turned, rewired or deleted.
   Undo (Ctrl+Z, or Cmd+Z on macOS) brings anything back, even a patch you
   loaded another one over.
3. **Learn to build.** In **Patches ▸ Tutorials**, open **1 First Sound**. There
   are twelve, a few minutes each, with the explanations on the canvas.

**Gallium FX** goes on a track that already has sound, like any effect. It opens
on the [board](#the-board): click **Add effect** and pick one. Playing a guitar?
Pick **Guitar Amp**, or open **Patches ▸ Effects ▸ Guitar Rig**.

**Without a DAW**, run the app that comes in the download. Click **Options ▸
Audio/MIDI Settings…** at the top left to choose where the sound goes, and tick
your keyboard under **Active MIDI inputs**. The yellow bar saying the audio input
is muted is only about microphones and guitars, so for playing notes you can
ignore it. To use one, put on headphones first (speakers would feed back into a
microphone), then click **Settings…** on the bar and untick **Mute audio input**.

## The editor

![The Gallium editor](images/editor.png)

1. **Graphs** — shows or hides the graph explorer.
2. **Graph explorer** — every graph in your patch, nested the way they're nested (see [Subgraphs](#subgraphs)).
3. **Patches** — the patches that come with Gallium, the tutorials, and your own (see [Patches](#patches)).
4. **New / Load / Save** — start over, open a patch file, or save one.
5. **Undo / redo** — point at one to see what it would undo.
6. **Breadcrumb** — which graph you're looking at. Click a part to go back up.
7. **Output meter**, and how much of your **CPU** Gallium uses.
8. **Keep that** — goes back over what you've just heard, to keep any of it (see [Keep that](#keep-that)).
9. **Settings** — skins, zooming and other preferences (see [Settings](#settings)).
10. **Board / Graph / Text** — the effects before Audio Out as a row of pedals (see [Effects and the board](#effects-and-the-board)), the canvas, or the patch as JSON text.
11. **Macro bar** — knobs that can each control many parameters at once (see [Macros](#macros-and-daw-automation)).
12. **Canvas** — where the nodes live.

The output meter's two
bars show how loud Gallium's output is, left above right. The light beside
them turns red if the output clips (goes over full scale) and stays red until
you click it. **CPU** is how much of each audio block's time Gallium uses;
it turns red at 80%, when your DAW may start to crackle.

A new instance starts with a small synth that's ready to play: a MIDI In, an
Oscillator and an Envelope (see [Building a patch](#building-a-patch)). It's silent until you play a note.
Gallium FX starts with Audio In wired straight to Audio Out, and opens on
the board, ready for effects.

## Building a patch

![The add-node menu](images/add-node-menu.png)

| To | Do this |
|---|---|
| Add a node | Right-click or double-click empty canvas, open a group, and pick a node type. The groups (Sound, Effects, Notes, Modulation, Math & values, In & out, Display, Subgraphs) each have a dot in the colour of their nodes' title bars. |
| Connect two nodes | Drag from an output dot (right side, blue) to an input dot (left side). Let go in empty space instead to add a node there, already plugged in. |
| Move a knob | Right-click it and choose **Add LFO** or **Add envelope**, or drop a cable on it. See [Moving a knob](#moving-a-knob). |
| Rewire or disconnect | Drag a cable away from the input it's plugged into, then drop it on another input, or on empty space to remove it. |
| Move nodes | Drag a node. Dragging any selected node moves the whole selection. |
| Select several nodes | Ctrl-click (Cmd-click on macOS) nodes, or Ctrl-drag a box on empty canvas. Ctrl+A selects everything, Escape nothing. |
| Copy, cut, paste, duplicate | Ctrl+C, Ctrl+X, Ctrl+V and Ctrl+D, or right-click a node. The copies keep their arrangement, the cables between them, their voice box if all of it was selected, and the macros that turn them. |
| Turn a node off | Click the switch at the left of its title bar, and again to turn it back on. See [Turning a node off](#turning-a-node-off). |
| Delete a node | Select it and press Delete (or Backspace), or click the **x** at the right of its title bar. Select several to delete them together. |
| Unplug a node | Right-click it and choose **Disconnect cables**. A right-click on one cable disconnects just that one. |
| Record a sound and play it back | Right-click the node, output or cable it comes from and choose **Resample**. See [Resampling](#resampling). |
| Undo / redo | Ctrl+Z / Ctrl+Shift+Z (Cmd on macOS), or the arrows beside Save. |
| Pan / zoom | Drag empty canvas, or scroll with two fingers on a trackpad / scroll the mouse wheel, or pinch on a trackpad. (A trackpad that pans when you'd rather it zoomed, or the other way round: see **Scroll wheel** in [Settings](#settings).) The controls at the bottom right zoom out and in, show the zoom (click it for 100%), and **Fit** the whole graph in view, as the **F** key does. A graph opens with all of it in view. Zoomed out below 45%, nodes show as blocks with their names (a Math node with its operation, a comment with its words), so a big patch still reads as a map (turn this off with **Simplify nodes when zoomed out** in [Settings](#settings)). |

Undo covers every change to the patch: nodes added, moved or deleted, cables,
knobs and settings, macros, waveforms, voice boxes, edits inside subgraphs, and
even New and Load. The line at the top right says what each undo or redo did
("Undo: Moved Filter"). A whole drag is one step, and so is a burst of typing or
a spin of the mouse wheel. The history lasts until the plugin is reloaded, even
if you close the window, and keeps the last 200 steps. Host automation of
macros isn't recorded, so playing back automation never fills it up.

In the text view, and in any box you're typing in, Ctrl+Z undoes your typing
instead. Some DAWs keep keys like Ctrl+Z for themselves, so if it does
nothing, check your DAW's option for sending keys to plugins.

Deleting still asks first; you can turn that off in [Settings](#settings).

Cables light up while they carry a signal, with dots travelling from the
output to the input, and fade back when it stops, so you can follow what's
actually flowing through a patch. A cable from a node that's producing
nothing stays dim.

A cable carrying sound also works as a level meter, so you can see where a
patch gets loud:

| Level | The cable |
|---|---|
| Below −80 dB | Dim, as if silent |
| −80 to −24 dB | Lit, brighter as it gets louder, in the skin's lit colour (pale blue in Dark) |
| −24 to 0 dB | Warms toward amber, reaching it at full scale (0 dB) |
| 0 to +6 dB and over | Turns red: louder than full scale, which clips if it reaches Audio Out like that |

The louder the signal, the faster its dots move. The meter rises at once and
falls back over about a quarter of a second, like a mixer's.

A cable carrying a value rather than sound — a frequency into an
oscillator, a cutoff, a Constant, a Range node's sweep — isn't metered, since
440 Hz isn't "loud": it lights evenly in the skin's lit colour whatever the
number. Constant, Range and Random always count as values; Oscillator,
Filter, Delay, Sampler and Audio In always count as sound (so an Oscillator
used as an LFO meters like sound). Anything else, such as a Math node, counts
as a value when it holds steady or goes past +12 dB, and as sound otherwise.

Your patch needs exactly one Audio Out, and it only makes sound once something
is connected to its **Left** and **Right** inputs. A new patch (**New**) starts
as a small synth that's ready to play: a **MIDI In** wired to an **Oscillator**
and an **Envelope**, with the Envelope setting the Oscillator's volume. Play a
key and you'll hear it.

**Two kinds of cable.** Most sockets are round and carry a sound or a value.
**MIDI** sockets and outputs are square and purple, and carry notes: a MIDI
cable only goes from a MIDI output into a MIDI socket. While you drag a cable,
the sockets it can't plug into fade back, so it's always clear where it can go.
See [Playing with MIDI](#playing-with-midi).

### Turning a node off

The switch at the left of a node's title bar turns it off, so you can hear what it
does without unplugging it.

- **An effect, a Math or a Range** lets what comes in straight out. That's a Filter,
  Shaper, Delay, Feedback, [subgraph](#subgraphs) or [Arpeggiator](#arpeggiator) too.
- **Anything that makes a sound or notes** is silent.
- **An Envelope** is all the way up while a key is down.

A node keeps running while it's off, so there's no click and no wait when you turn it
on again, and a reverb still has its tail. To turn several on or off at once, select
them, right-click one and choose **Turn off** or **Turn on**. A patch remembers what's
off, and so does undo.

## Setting inputs

Every input on every node can be driven in one of four ways:

- **A value** — each setting has a line with its socket, its name, its number and a
  knob. Drag the knob or the number up and down, or click the number to type one.
  Hold **Shift** while dragging for fine steps, and double-click the knob to put it
  back to its default. Frequencies and times can be typed in
  either unit: 1.2k or 1200 for a frequency, 1.5 s or 1500 for a time. Where there's
  more than one unit, like Hz and BPM, click the one beside the number to change it.
- **A cable** — connect another node's output. A connected input ignores its knob.
- **MIDI** — a MIDI In's values (velocity, mod wheel...) are outputs like any
  other: see [Playing with MIDI](#playing-with-midi).
- **A macro** — see [Macros](#macros-and-daw-automation).

To have a knob move by itself, see [Moving a knob](#moving-a-knob).

A knob whose range runs from negative to positive (Feedback, Detune,
a Sampler's Speed, a negative Constant) fills outward from zero, with a small tick
marking zero, so you can see at a glance which side of zero it's on.

Signals are just numbers, so a cable can carry audio or a slow control value
alike. Feed an oscillator into a filter's **Cutoff** and you get audio-rate
modulation; feed a slow one through a **Range** node and you get an LFO sweep.

**A cable carries stereo** when what comes out of a node is wider than mono: an
Oscillator with [Unison](#unison), or the **Stereo** output of a Sampler or an
Audio In. One cable then takes both sides through a Filter, a Shaper, a Delay, a
Feedback or a Math, and into a subgraph. In a socket called Left or Right you get
that side; in one that sets a number, the two mixed.

## Moving a knob

![Right-clicking a knob, and what Add LFO makes](images/moving-a-knob.png)

Right-click any knob or number (or its socket):

- **Add LFO** has it go up and down in time with your song.
- **Add envelope** has it rise and fall with each note.
- **Connect to** uses something that's there already: an Envelope, an LFO, a Random,
  or how hard you play, the mod wheel or the pressure on the keys.

Or drag a cable from any output and drop it on the knob. Unison's knobs only have a
socket once there's a cable in it. **Show socket**, in the same menu, gives one an
empty socket to begin with.

Either way you get ordinary nodes, wired up and set to move the knob around where
you had it. The **Range** in between is how far it goes: drag its two ends, or its
**Min** and **Max**. Change the LFO's rate and shape, or the Envelope's, as you would
any other. If you don't like it, Ctrl+Z takes it all out at once.

A knob can be moved by several things. Right-click it again and add another, and a
**Math** puts them together. **Disconnect** in the same menu leaves the knob to you.

In a [voice box](#playing-once-per-note), Add envelope puts the Envelope in the box
too, so each note has its own. An LFO stays outside, so they all move together.

## Nodes

![A selection of nodes](images/nodes.png)

| Node | What it does |
|---|---|
| **Oscillator** | Sine, saw, square, triangle, a custom shape you draw or build from harmonics (click the picture of its waveform; see [Custom waveforms](#custom-waveforms)), or a whole row of shapes to move through (see [Wavetables](#wavetables)). **Frequency** in Hz or synced to tempo; **Detune** in cents; **Phase (FM)** takes a sound that pushes the wave back and forth, for growls and bells (see [FM](#fm)); **Volume** is its level. **+ Warp** bends its wave out of shape (see [Warps](#warps)), and **Unison** thickens it into several copies (see [Unison](#unison)). Wire its **MIDI** socket to play notes. Then **Poly** plays chords, and with it on, **Start Phase** sets where in its cycle each new note starts. Saw, square and triangle are band-limited at audio pitches, so high notes stay clean instead of turning harsh; below 20 Hz (as an LFO or clock) they're the exact plain shapes. |
| **Constant** | Outputs one value. Useful for feeding the same number into several inputs, or as a volume for a Math multiply. Its knob goes from 0 to 1; type a bigger (or negative) number and the range grows to fit it. |
| **Math** | Add, subtract, multiply, divide, modulo or power of **A** and **B**, sample by sample. Multiply is your volume control and VCA. An input with no cable uses the number in the box beside it: click it to type, or drag it up and down (Shift for fine steps). So a Multiply with only **A** wired and 0.5 in **B** halves its input. |
| **Filter** | Lowpass, highpass or bandpass with **Cutoff**, **Resonance** and a 6–24 dB/oct slope. The graph shows what it does to each frequency from 20 Hz to 20 kHz, and moves with anything that moves the filter. Drag the dot sideways for Cutoff, up or down for Resonance. |
| **Shaper** | Bends a sound's waveform, from a little warmth to heavy distortion. **Drive** is how hard, in dB. Four curves: **Soft** rounds it off, **Tube** does that more on one side, **Hard** clips it flat, **Fold** turns the peaks back on themselves. **Bias** pushes the sound off centre first, which brings out the even harmonics. The graph is the curve (in across, out up), lit as far as the sound reaches. |
| **Range** | Maps a −1…+1 signal onto **Min**…**Max**. Tick **Log** for a frequency-style curve centred on **Mid**, and **0-1** if what's coming in goes from 0 to 1, as an Envelope or a mod wheel does. Its graph shows the mapping (Input across, output up) with a dot where the Input is now: drag the Min, Max and Mid handles up or down to set them (Shift for fine steps, double-click to reset). |
| **Delay** | A clean delay line up to 2 seconds, in ms, samples or tempo-synced. |
| **Feedback** | A delay with its own feedback built in — an echo in one node. **Feedback** is limited to ±0.98 so it can never run away. |
| **Random** | Random values from −1 to 1: white noise by default, or stepped or smoothly drifting modulation. See [Random](#random). |
| **Envelope** | An ADSR envelope: a 0–1 signal that rises when a note starts and falls away when it ends. See [Envelope](#envelope). |
| **MIDI In** | Brings notes from your keyboard or DAW into the patch, for any node with a MIDI socket. See [Playing with MIDI](#playing-with-midi). |
| **Arpeggiator** | Plays the notes of a chord one after another, in a pattern you draw or a ready-made one. See [Arpeggiator](#arpeggiator). |
| **Audio to MIDI** | Turns sound into notes: a drum that sets off a synth, or a voice that plays one. See [Audio to MIDI](#audio-to-midi). |
| **Sampler** | Plays an audio file. See [Sampler](#sampler). |
| **Audio In** | The audio your DAW sends into Gallium, as **Left** and **Right**, or both in one cable as **Stereo**. See [Getting audio in](#getting-audio-in). |
| **Visualizer** | Oscilloscope, spectrum or vectorscope. See [Visualizer](#visualizer). |
| **Comment** | A note on the canvas: type what a part of the patch does, or why you chose a value. Drag its corner to resize it. Makes no sound. |
| **Audio Out** | Where the patch reaches your speakers. One per patch. |
| **Graph Input / Graph Output** | The sockets of a subgraph. See [Subgraphs](#subgraphs). |

Gallium doesn't limit levels: a hot signal reaches your DAW at full volume, so
keep a **Math** multiply (or a Volume macro) before Audio Out.

## Custom waveforms

![Drawing a waveform](images/custom-wave-draw.png)

Every Oscillator shows its waveform in a small picture beside its sockets.
Click it (or pick **Custom** in its waveform menu) to open the waveform
editor. It starts from the shape the Oscillator has, and every change plays
straight away, as the Oscillator's **Custom** waveform. Press Escape or click
outside it to close it.

- **Draw**: drag across the display to draw one cycle of the waveform.
  **Smooth** softens sharp corners.
- **Harmonics**: build the same shape additively, like Serum's harmonic
  editor. Each bar is one harmonic: drag across the top row to set their
  levels and the bottom row to set their phases (0 in the middle).
  Right-drag clears bars, and double-clicking a phase sets it back to 0.
  The shape they make is drawn above the bars.
- **Start from** Sine, Saw, Square or Triangle to begin from a basic shape.

![Building a waveform from harmonics](images/custom-wave-harmonics.png)

The two views are the same waveform: draw something, then switch to
Harmonics to see (and change) what it's made of. Custom waveforms are
band-limited, so they stay clean on high notes instead of turning harsh,
and they're saved with the patch.

**Add a wave** makes a [wavetable](#wavetables) of it, starting with two of the
same: change one, and you can move between them.

## Wavetables

![An Oscillator playing a wavetable](images/wavetable.png)

A wavetable is a row of waveforms, and an Oscillator can play any of them or
move through them as a note sounds: a sine that opens into a saw, a bass that
growls, a pad that never sits still. Click the last of an Oscillator's waveform
buttons.

- **WT Position** is where in the row it is: 0% is the first wave and 100% the
  last. Wire an Envelope, an LFO or anything else into its socket to move it as
  you play, or give it a macro. You can also drag up and down on the big picture.
- **WT Blend** is how it gets from one wave to the next. At 100% each blends into
  the next, so there are no steps. At 0% it jumps from wave to wave. In between,
  it stays on each one for a while and blends quickly.
- **The big picture** is the whole wavetable, with the wave that's playing lit up.
  The small one at the top of the node is that wave by itself.

**Choosing one.** Click the name of the wavetable, or the arrows either side of it
for the next and the last.

![Choosing a wavetable](images/wavetable-browser.png)

Twenty come with Gallium. A click plays one straight away and the box stays open, so
you can hold a note and go through them; the up and down arrow keys do that too.
Type to search. **Load…** plays a file from anywhere else, and makes a wavetable
from any other sound: a voice, a chord, a growl, or what a Sampler in the same
graph plays.

**Changing one.** Click the small picture to change the wave at the WT Position,
the same way as a [custom waveform](#custom-waveforms). The waves are all along
the bottom: click one to go to it, drag it to move it, **Add** a copy of it to
change, or **Delete** it. Ctrl+Z (Cmd+Z) goes back a step.

![Changing a wave in a wavetable](images/wavetable-editor.png)

What you change is yours, and goes by another name ("Growl edited"): the wavetable
it was made from stays as it is. It's saved with the patch, like a
[sample](#where-your-samples-are-kept). **Save as…** also puts it in your
wavetables, for other patches.

### Your own wavetables

They're WAV files, in `Documents/Gallium/Wavetables`. Any made for Serum, Vital and
most other synths work: put them in that folder, which **Open folder** shows. Each
folder in it is listed by itself, and the folders inside that are its groups. If a
set came as a zip, you can also just drop it on Gallium's window.

**Selling or sharing some?** There's nothing to make for Gallium: a zip of WAV
files works here and in other synths. Each file is one wave after another, 2048
samples a wave and at most 256 waves, in mono, which is what **Save as…** writes.
Gallium also reads the tags any WAV file can have, which most audio editors and
tag editors can fill in:

- **Artist**: who made it, shown above the list.
- **Copyright**: a web address in this one (or in the comment) becomes a link
  there, to your shop, say.
- **Comment**: a line about the wavetable, shown below its name.

## Warps

Click **+ Warp**, in the corner of an Oscillator's picture, and it gets a line with a
menu, a knob and a socket of its own. Turn the knob and the wave bends out of shape,
which the picture shows. It works on every waveform, drawn ones and wavetables too, and
does nothing until you turn it. Move it while a note plays: that's where the sound is.

- **Bend** goes both ways. Above 50% it pulls the wave in to the middle of its cycle, and
  below 50% it pushes it out to the sides.
- **Sync** goes through the wave more than once a cycle, up to 16 times, and starts it
  again with each one. Sweep it for the tearing lead that two synced oscillators make.
- **Mirror** goes through the wave and then back again.
- **Squeeze** fits the wave into less of its cycle, with silence after it. The sound gets
  thinner and more hollow.
- **Steps** stops at fewer and fewer places in the wave, like an old games console.

An Oscillator can have four, and two can be the same. Each works on what the one above it
made, so their order matters: drag one by its dots to move it. Its cable or macro goes
with it. The menu changes what kind it is, and **Remove**, at the bottom, takes it out.

Double-click a knob to put it back to where it does nothing. A warp takes more CPU than a
plain wave, for every note and every one of Unison's copies.

## Unison

![An Oscillator with Unison on](images/unison.png)

Tick **Unison** and an Oscillator plays each note as several copies of itself, a
little out of tune with each other and spread from left to right. It's what makes
a lead huge and a pad wide.

The picture of the waveform shows what each setting does as you change it, with the
other copies drawn faintly behind the wave. They fan out with Spread, take on two
colours with Width (one for each side), shrink with less Blend, and start apart with
Phase Spread. Their distances are exaggerated, or you couldn't see them.

- **How many**: the box beside it, up to 16. Drag it up and down, or click it to type.
- **Spread**: how far apart they are in pitch. The outermost are this many cents from
  the note. Around 10 is gentle, 20 to 30 is a big lead, and more than that drifts
  out of tune.
- **Width**: how far apart they are from left to right. At 0% they're all in the
  middle.
- **Blend**: how loud the outer copies are next to the middle one.
- **Phase**, short for Phase Spread: at 100% each copy starts somewhere else in its cycle, a little
  differently on every note, so notes begin smoothly. At 0% they start together, which
  hits harder and sweeps like a flanger afterwards.
- **WT**, short for WT Spread, with a [wavetable](#wavetables): how far apart they are along it. The
  big picture lights up where each one is.
- **Spacing** is where they are within the Spread: Smooth, Even, Close or Random.
  Even ones beat together in a steady pulse. Smooth ones don't. Close ones gather
  round the note, for a tighter sound.
- **Octaves**: the menu at the bottom. It starts on **One pitch**. The
  others put some of the copies an octave up, an octave and a fifth up, two octaves up,
  or an octave down.

It stays about as loud however many there are. Each one takes a little CPU, for every
note you hold, so try 5 or 7 before 16. The sound is stereo from here on, in one
cable: wire it straight into a Filter or an effect, and into both sides of the
Audio Out.

## FM

![One Oscillator pushing another through Phase (FM)](images/fm.png)

Wire one Oscillator into another's **Phase (FM)** socket and it pushes the second
one's wave back and forth as it plays. That adds harmonics, so the tone turns
brighter and harsher, but the note stays in tune however far you go. It's how
growling basses, bells and electric pianos are made.

- **How much**: the first Oscillator's **Volume**. At 0 you hear the second one
  as it is; around 0.1 it has a little bite; at 1 it's a full growl.
- **Movement**: wire an LFO, an Envelope or a macro into that Volume and the
  tone moves with it. A BPM-mode Oscillator gives a wobble in time with the
  song, and its own Volume is how deep the wobble goes. Tick its **Full** for
  all the way at 1; without it, it's mild. It pushes as hard below 0 as above, so you hear it growl twice
  in each cycle.
- **Character**: the first Oscillator's pitch. Wire both to the same MIDI In,
  then use the first one's **Detune**: the same note or an octave up (1200) is
  solid, a fifth (702) is rougher, and anything in between rings like metal.
- **More**: use a saw or a drawn wave instead of a sine, or push the first
  Oscillator with a third one.

Any sound can go into Phase (FM), not just an Oscillator's. Much louder ones, like
a sample or the track Gallium is on, usually need turning down with a Math
multiply first.

For chords, put both Oscillators in a [voice box](#playing-once-per-note),
so each note is pushed by its own. Otherwise every note is pushed by all of
them at once.

Strictly speaking this is phase modulation, which is what the Yamaha DX7 and most
synths since have called FM, so the socket has both names. For frequency modulation
to the letter, wire into **Frequency** instead, which takes a pitch in Hz. That goes
out of tune as you push it harder.

## Playing with MIDI

![MIDI In nodes splitting the keyboard between an oscillator and a sampler](images/midi.png)

Notes reach a patch through a **MIDI In** node. Its purple **MIDI** output
connects to the **MIDI socket** of any node that plays notes, and that node
then plays whatever the MIDI In hears:

| Node | With its MIDI socket wired |
|---|---|
| **Oscillator** | Plays the note's pitch, with pitch bend, and goes silent when no key is held. Its Frequency says MIDI, and its knob rests. Tick **Poly** to play chords: up to 8 notes, or as many as you set beside it, up to 32. |
| **Sampler** | Plays the sample transposed to each key (its Root note plays it as recorded: middle C, unless you change it). See [Sampler](#sampler). |
| **Envelope** | Starts with each note and releases when you let go. See [Envelope](#envelope). |
| **Subgraph** | Passes the notes to the MIDI sockets inside, through a MIDI Graph Input. See [Subgraphs](#subgraphs). |

A node whose MIDI socket isn't wired ignores MIDI entirely: an Oscillator just
plays its Frequency, a Sampler plays from its Play button. So the cables always
show what plays what.

**Wiring up**: drag from the MIDI In's output to a socket, like any cable. Or
click an empty MIDI socket to pick a MIDI In from a menu, or add a new one
there. A node you add to a patch with exactly one MIDI In is wired to it
straight away.

**What a MIDI In listens to**:

- **Channel**: all, or just one (1–16), to play different parts from different
  DAW tracks or keyboard zones.
- **Notes**: the lowest and the highest key it passes on. Type them (C2, F#3), drag
  them up and down, or click **Learn** and play the lowest key, then the highest.
- **Transpose**: shifts every note by this many semitones (12 = an octave).

**Playing it with the mouse.** Click its keys, or drag across them. Lower down on a
key is louder. The arrows either side move along the keyboard. Tick **Hold** and keys
stay down until you click them again, for a chord while you turn knobs. Only the node
you click plays, on its own channel and with its Transpose. A key you play on your
keyboard lights up too: purple when the node passes it on, grey when it's outside its
range, and an arrow lights up if it's further along. Keys outside the range are dark.

Use several MIDI In nodes to **split** the keyboard (a bass oscillator on the
low keys, a sampler on the rest, as above) or to **layer** two sounds on the
same keys, an octave apart. The **Singer** instrument is split: its low keys choose
a sound, and the rest sing it. Changing a MIDI In's settings while you hold a note
never leaves a note stuck: a note always ends as the note it started as.

**Values**: tick **Show values** and the MIDI In gets these outputs, ordinary
signals you can wire into anything, a Math node, a Range, a filter's cutoff:

| Output | Gives |
|---|---|
| **Pitch** | The note's frequency in Hz, with pitch bend |
| **Gate** | 1 while a key is held, 0 otherwise |
| **Velocity** | How hard the note was played, 0–1 |
| **Note** | The note number, 0–127 (middle C is 60) |
| **Bend** | Pitch bend, in semitones |
| **Mod Wheel** | The mod wheel, 0–1 |
| **Pressure** | Channel pressure (aftertouch), 0–1 |
| **CC** | The controller number chosen beside this output (74 to start with), 0–1 |

For example, **Velocity** into a Math multiply after the oscillator makes notes
louder the harder you play, and **Mod Wheel** into a **Range** (Min 200, Max
8000) into a filter's **Cutoff** opens the filter as you push the wheel. These
follow the most recent note held; Pitch, Note and Velocity keep the last note's
value after you let go, so a release isn't cut short. While any value is wired,
**Show values** stays ticked.

**Patches from earlier versions**, which followed MIDI with tick boxes
("Freq follows MIDI", "Follow MIDI"), are wired up to a MIDI In automatically
when opened, and sound the same. Inputs set to a MIDI value in the
[text view](#text-view) still work too:

| Value | Gives |
|---|---|
| `"midi:note"` | The held note number, 0–127 |
| `"midi:velocity"` | Velocity, 0–1 |
| `"midi:pitchbend"` | Pitch bend in semitones |
| `"midi:modwheel"` | Mod wheel, 0–1 |
| `"midi:pressure"` | Channel pressure, 0–1 |
| `"midi:cc74"` | Any controller number, 0–1 |

They read every note from every channel, so a MIDI In's value outputs are the
better choice in new patches.

## Arpeggiator

![An Arpeggiator with a drawn pattern](images/arpeggiator.png)

Hold a chord and the Arpeggiator plays its notes one after another, in time
with your DAW. It takes MIDI in and puts MIDI out, so it goes between a MIDI In
and whatever should play the pattern: an Oscillator, an Envelope, a Sampler, a
[voice box](#playing-once-per-note), a [subgraph](#subgraphs), or another
Arpeggiator. Add one to a patch with a single MIDI In and it goes in front of
everything that MIDI In plays; delete it and they're joined up again. The
**9 Arpeggiator** tutorial is a small patch to try it in.

**The pattern.** Each column of the grid is a step. Each row is a note of the
chord you hold, the lowest at the bottom, so the same pattern works on any
chord; rows past the end of the chord are its notes an octave up. While you
play, the rows show the notes' names.

| To | Do this |
|---|---|
| Draw | Drag across the steps. Along a row makes one long note; moving onto another row starts the next. Hold Shift for a separate note on every step. |
| Add a chord | Click more than one row in the same step. |
| Remove a note | Click it, or right-drag across several. **Clear** removes them all. |
| Change a note's length or row | Drag it. |
| Set how hard steps play | Drag across the bars under the grid. At the bottom, a step is a rest. Double-click a bar for full. |

The bars set each step's velocity, which does nothing by itself, just like
playing harder: use the **Velocity** output for that (see below).

**Ready-made shapes.** The menu has **Up**, **Down**, **Up and down**, **As
played** (the order you struck the keys) and **Random** (never the same note
twice in a row, and the same every time your song plays). The grid shows what
they do. Draw on it to turn what you see into a pattern of your own.

- **Steps**: how many before the pattern starts over, 1 to 32. 16 steps of 1/16
  is a bar; an odd number like 7 drifts against it. A shape goes on through the
  chord from one round to the next.
- **Rate**: how long a step is, with the same **4/4**, **Trip** and **Dot**
  choices as other [tempo-synced](#tempo-sync) nodes. You can type any length,
  like 5/16.
- **Gate**: how much of its length each note is held for. At 100% one note ends
  as the next begins; past that, they overlap.
- **Swing**: how late every second step is, up to half a step. 67% is a triplet
  feel.
- **Octaves**: how many octaves a shape climbs through. A pattern plays an
  octave higher each time round instead, then starts over.
- **Density**: how many of the steps play. As you turn it down, the ones with
  the shortest bars drop out first, then the ones furthest off the beat; the
  grid dims them. The notes that are left don't change.
- **Restart on new chord**: each new chord starts from the first step. Untick
  it and the pattern follows the song: a chord joins in at whichever step the
  song is on.

Rate, Gate, Swing, Octaves and Density have sockets, so a cable or a macro can
turn them (Density with the mod wheel, say). A Rate turned that way always lands
on a note length.

The first note of a chord sounds as soon as you play it. The rest fall on the
song's 1/16s (or whatever Rate is), so a chord played slightly early or late
still ends up in time. With the DAW stopped, the pattern starts from the moment
you play, at the DAW's tempo.

**Values**: tick **Show values** for the **Pitch**, **Gate**, **Velocity** and
**Note** of the note it's playing, as ordinary signals, the same as a [MIDI
In's](#playing-with-midi).

## Audio to MIDI

![An Audio to MIDI catching the kicks of a drum loop](images/audio-to-midi.png)

Audio to MIDI listens to a sound and plays notes from it. Its **MIDI** output
works like a MIDI In's, so the notes can play anything with a MIDI socket: an
Oscillator, an Envelope, a Sampler, an [Arpeggiator](#arpeggiator), a
[voice box](#playing-once-per-note) or a [subgraph](#subgraphs). In the
**10 Audio to MIDI** tutorial, the kick of a drum loop plays a bass.

To use what's on your track, put Gallium FX there and wire
[Audio In](#getting-audio-in) into its **In**.

**When a note starts.** The picture shows the last two seconds of what it hears,
and the **Threshold** as a line across it. When the sound passes the line a note
starts, and when it drops back under, the note ends. The marks along the top are
the notes. Drag the line until only the sounds you want get past it.

- **dB** goes by how loud the sound is. Use it for anything you can hear.
- **Value** goes by the signal itself, for anything you can't: an LFO, a Random,
  an Envelope. A slow Oscillator plays a note every time it rises past the line,
  with nobody holding a key.

To catch one drum out of a loop, put a Filter in front: a low-pass at 90 Hz lets
the kick through, a band-pass around 3 kHz mostly the snare.

**Which note it plays.**

- **Fixed note** plays the note you set. Wire something into the **Note** socket and
  each note is whatever that says as it starts.
- **Follow pitch** plays the note it hears, so you can hum a bassline and have a
  bass play it. It follows one note at a time, from a low bass (40 Hz) to the
  highest you can hear, but not a chord. It moves when the voice settles on
  another note, with or without a breath between, and skips the notes a slide
  passes through.
- **Velocity** is how hard it plays them, as on a keyboard. At 0% it plays none.
- **Keep notes in** moves every note to the nearest one in a key.

Threshold, Note and Velocity have sockets, so a cable or a macro can set them.

**How soon.** A note starts 1.3 ms after the sound passes the line. Following a
pitch takes a little longer, because it has to hear the note first: 10 to 20 ms
for a high voice, 30 ms for a low one, and up to 45 ms for the lowest bass.

**Values**: tick **Show values** for the **Pitch**, **Gate**, **Velocity** and
**Note** of the note it's playing, the same as a [MIDI In's](#playing-with-midi),
and two more for Follow pitch. **Heard** is the exact pitch of the sound in Hz:
wire it into an Oscillator's Frequency and it follows every slide and wobble. **In
Tune** is the nearest note to that in the key you chose. It doesn't wait for a
slide to settle, as Pitch does, so a slide becomes a run of notes. In Tune divided
by Heard is how far a voice has to move to be in tune, which is all the **Pitch
Correction** [effect](#effects-and-the-board) needs to know. Both are always 24 ms
behind the sound, so put the sound through a Delay of 24 ms to use it together
with them.

## Playing once per note

Most nodes run once and are shared by every note: a filter after an
oscillator filters the whole chord at once, a Delay echoes everything into
it. Three things make part of a patch play **once per note** instead, so each
key gets its own copy:

| Use | What plays per note | Good for |
|---|---|---|
| The Oscillator's **Volume** socket | Its volume: an Envelope wired straight into it runs one copy per note | Plucks and pads, the quickest way |
| A **voice box** on the canvas | Every node inside the box | Per-note filters and anything else, visible on the canvas |
| **Once per note** on a Subgraph node | Everything inside the subgraph | A reusable voice to drop into other patches |

**New** starts with the first one: MIDI In → Oscillator (Poly on) → Audio Out,
with an Envelope in the Oscillator's **Volume** socket. A strummed chord starts
string by string, and each note fades out over the Envelope's Release after you
let go.

**Voice boxes**: right-click empty canvas → **Voice Box** (or **Voice Box
Around Selection**). Drag nodes in or out by their top-left corner. Drag the
header to move the box with its nodes, and the bottom-right corner to resize
it. Click the voice count in its header ("16 voices ▾"), or right-click the
header, to set how many notes it plays at once, or to delete it. With **A
repeated note gets a new voice** ticked there, striking a key again leaves the
last strike to die away by itself, as a piano does. Without it, the same voice
starts again from wherever it is, which can click on short, percussive sounds.

**Per-note subgraphs**: tick **Once per note** on a Subgraph node and pick how
many voices. Give it a MIDI Graph Input inside, and wire your MIDI In to it. Or
put a MIDI In inside it instead: the values it shows (Note, Velocity) are then
each voice's own. Concert Grand's **Piano** works this way.

Some patches to try:

- A per-note filter pluck: in a voice box, Oscillator → Filter → Math
  **Multiply** ← Envelope, and Envelope → Range (Min 200, Max 4000) → the
  Filter's Cutoff. Drag the Filter out of the box and every note shares one
  filter instead.
- An Oscillator in a voice box whose Volume comes from an Envelope outside the
  box: each note still gets its own envelope.

**How it behaves**:

- Volume: only an Envelope wired **straight** into it runs per note. Through a
  Range or Math node first, it's one shared envelope again. Anything else in
  Volume just sets the level.
- Cables leaving a voice box or a per-note subgraph carry every note added
  together; a value leaving one follows the newest note. Signals coming in are
  shared by every note.
- A note keeps sounding while anything in it is still releasing (an Envelope,
  or an Oscillator's Volume envelope); otherwise it stops when you let go.
- Some nodes always run once wherever they are: MIDI In, Arpeggiator, Audio to
  MIDI, Audio In and Out, Visualizer, Graph Input and Output, and Subgraph nodes
  (a per-note subgraph inside a voice box still plays per note on its own). So does
  whatever an Arpeggiator or an Audio to MIDI works from, like a Filter in front of it.
- A voice box inside a per-note subgraph adds nothing: all of it plays per
  note already.
- Inside a voice box or a per-note subgraph each voice plays one note, so the
  Oscillator's and Sampler's **Poly** switches don't matter there.

In the [text view](#text-view), voice boxes are listed under `voiceboxes`
(each with the `nodes` in it, `voices`, and `restrike`, true if a repeated
note gets a new voice), and a per-note Subgraph node has `pernote`, `voices`
and `restrike`.

## Getting audio in

The **Audio In** node outputs whatever your DAW routes into Gallium. Which
build you use decides how easy that is:

- **Gallium** (the instrument, default) always receives MIDI. To feed it audio
  too, route a track into its sidechain input — in Ableton Live, Bitwig,
  Reaper and Cubase this is in the device's sidechain or routing settings. In
  FL Studio, load Gallium inside **Patcher** and wire audio into it there.
- **Gallium FX** (the effect, in the same download)
  goes on an audio track's insert slot and receives that track's audio with no
  setup. Not every host sends MIDI to an effect.

To check it's working: wire Audio In **Left/Right** straight to Audio Out,
and you should hear the input passing through. (A new Gallium FX patch
starts like that.)

## Effects and the board

Gallium comes with ready-made effects: **Drive**, **Bit Mangler**,
**Guitar Amp**, **Filter**, **Pitch Correction**, **Chorus**, **Flanger**,
**Tremolo**, **Tape Delay**, **Reverb**, **Compressor**, **Master Chain** and
**Stereo Width**. Each is an ordinary [subgraph](#subgraphs) with **Left** and **Right** in and out,
and its controls are knobs on its node. Open one to see how it works, or
change it.

**Add one with no patching:** right-click the canvas and choose **Add
effect before output**. The effect goes just before Audio Out: whatever fed
Audio Out now feeds the effect, and the effect feeds Audio Out. Add another
and it goes after the first, so effects chain up in the order you add them.
(If only Audio Out's Left was wired, a mono sound, it feeds both of the
effect's inputs.) **Subgraphs ▸ Built-in effects** places one where you
clicked instead, wired to nothing.

An effect is copied into your patch when you add it, so the patch sounds
the same wherever it's opened. Adding the same effect again links to the
copy already there.

**Guitar Amp** is a whole amplifier, for a guitar plugged straight into your
audio interface. Don't put another amp or cabinet plugin after it.

- **Gain** goes from clean, through crunch, to high gain. **Tight** thins out
  the lows before the distortion, which keeps fast low riffs clear.
- **Voice** is what kind of amp it is: glassy, with the middle scooped out, at
  one end, and thick and barking at the other.
- **Bass**, **Middle**, **Treble** and **Presence** set the tone. **Master** is
  how hard the power amp works: turned up, it squashes and thickens.
- **Gate** cuts the hum and hiss between notes. Turn it down if it cuts the ends
  of notes off, or to 0 to switch it off.
- **Cabinet** is the speaker's size, **Mic** goes from dark to bright, and
  **Room** adds the room it stands in. **Width** spreads it across both
  speakers, like the same part played twice.
- **Level** is only volume. **Gain** and **Master** leave the volume about where
  it was, so you can compare settings fairly.

The **Guitar Rig** patch (Patches ▸ Effects) has it between a compressor, a
drive pedal, a chorus, an echo and a reverb.

**Pitch Correction** tunes a voice, or anything else that plays one note at a
time. Choose the song's key first: open the effect (the arrow on its pedal) and
set **Keep notes in** on the Audio to MIDI inside. Left on **Any note**, it pulls
each note to the nearest semitone.

- **Speed** is how quickly it does that. All the way up, every note snaps into
  place, for the hard, robotic effect, and a slide turns into steps, one for each
  note of the key. Lower, more of the voice's own slides and vibrato come through.
- **Amount** is how far it goes: at 50%, a note 40 cents flat ends up 20 flat.

Put it first in the chain, on a dry recording of a single voice; it can't tune a
choir or a chord. It has to hear a note before it can tune it, so what comes out
is about 30 ms behind what goes in. Your DAW is told, and makes up for that when it
plays a recorded track. You'll still hear it if you sing through it live. (One
that was put in a song before Gallium 0.1.5 doesn't tell the DAW, so that nothing in
that song moves. Take it out and add it again to change that.)

The **Pitch Correction** patch (Patches ▸ Effects) is the same thing laid out on
the canvas, with the key in view.

### The board

**Board**, beside Graph and Text, shows the effects just before Audio Out
as a row of pedals:

![The board in Gallium FX: Audio In, then Drive, Chorus (off) and Reverb, then Audio Out](images/board.png)

- **Source**, on the left, is everything that feeds the first effect: the
  synth, or Audio In in Gallium FX. Click it to see it in the Graph view.
- Each **pedal** has its effect's knobs. The **footswitch** turns it off
  (its light goes out): the sound passes through untouched, as with the switch on its
  [node](#turning-a-node-off). The **arrow**
  opens it in the Graph view; the **cross** removes it and joins up what
  was either side of it.
- **Drag a pedal's name** to move it along the chain.
- **+** between pedals adds an effect there; **Add effect** adds one at the
  end. Both open the effect list: type to search it by name, description or
  kind, and press Return to add the highlighted one.
- **Right-click a knob** and choose **Add to macro bar** to make a macro
  that turns it: macros are what your DAW can automate (see
  [Macros and DAW automation](#macros-and-daw-automation)). The pedal's
  knob and the macro then turn together; right-click the knob again to free it.

Everything on the board is an ordinary edit of the graph: each change is
one undo step, and the Graph view shows it too. The board only shows a
plain chain: a run of effects, each fed by the one before, the last
feeding Audio Out. If you patch around one in the Graph view (split it,
send its output elsewhere too, feed it from two places), the board shows
the part of the chain that's still a plain chain, and the rest counts as
the Source. Nothing is lost.

## Macros and DAW automation

![Macros controlling a filter](images/macros.png)

A macro is one knob that can move any number of parameters at once, each over
its own range.

1. Click **Add macro** above the canvas (or **+** beside your macros) to add
   one. Double-click its name to rename it; click the colour swatch to change
   its colour. Its value shows beside its knob.
2. Click the macro's **Link** button. It lights up, and so does every input
   the macro could turn.
3. Click one of them: a knob, a number such as Math's **B**, or just the socket or
   its name. A small box opens with the two ends of the range the macro sweeps: type
   them, or drag up and down. An arc around the knob, in the macro's colour, shows it.
4. Turn the macro. Everything linked to it moves with it.

Or right-click any input and choose **Link to macro**. **New macro** in that
menu makes one for it. An input with a cable in it can't be linked until you
unplug the cable.

To change the range, drag the knob to move all of it up or down, or click the number
beside it for a box with the two ends: type them, or drag them. You can also
right-click any input and choose **Set range...**.

**Unassign from macro**, in the same menu, takes an input off its macro. The
macro's **x** (point at the macro to see it) deletes the macro. Either way,
knobs and numbers keep the value they had at that moment.

**DAW automation:** each macro in the top-level graph appears in your DAW as
**Macro 1** … **Macro 32**. Automate those, and the macro moves exactly as if you
turned it. A parameter that isn't linked to a macro can't be automated, so
link anything you want to automate to a macro first.

## Tempo sync

![Oscillator and Delay in BPM mode](images/tempo-sync.png)

Click the unit beside an Oscillator's Frequency, or a Delay's or Random's Time, and
choose **BPM** to put it in time with your DAW. The knob then steps through note
lengths — 1/16, 1/8 t, 1/4. and so on — instead of raw numbers.

- **4/4**, **Trip** and **Dot** choose which note lengths the knob offers:
  straight, triplet, dotted, or any mix.
- The rate follows tempo changes automatically, staying on the note length you
  picked. Tick **Live tempo** instead to re-pick the nearest length every time
  the tempo changes, like a hardware sync knob.
- While the DAW plays, a BPM-mode Oscillator also stays lined up with the song:
  a 1/4 cycle restarts on every beat and a 1 bar cycle on every bar, wherever
  you start playback or loop from. (With **Live tempo** ticked it free-runs.)

A slow BPM-synced oscillator makes a tempo-locked LFO. The quickest way to get one is
to right-click what it should move, a filter's Cutoff say, and choose **Add LFO** (see
[Moving a knob](#moving-a-knob)). To make one yourself, wire the Oscillator through a
**Range**, and tick its **Full**. It then goes all the way from −1 to
1, so the Range gets from its Min to its Max. Without Full it's only as loud as a
sound, about a fifth of that.

**Any length:** type one into the number as a fraction of a whole note.
5/16 or 7/8 makes a cycle that doesn't fit a 4/4 bar, so it falls in a
different place each time round: a 5/16 pattern over a 4/4 beat takes five
bars to come back to where it started. It stays in time with the song just the
same. Turning the knob goes back to the lengths it steps through.

## Random

![Random as noise, eased steps, and a smooth tempo-synced drift](images/random.png)

The Random node puts out random values from −1 to 1. Its settings decide how
often a new value comes and how the output gets there:

- **Time** is how long each value lasts before a new one is picked, in
  samples (**smp**), **ms**, **Hz** (new values per second, like an LFO's rate) or
  **BPM** (note lengths, like [Tempo sync](#tempo-sync)).
  The default, 1 sample, is a new value every sample: white noise. Switching
  unit keeps the same speed, so 120 ms becomes 5292 samples at 44.1 kHz,
  8.33 Hz, or 1/16 at 120 BPM. In BPM, while your DAW is playing, new values land exactly
  on the beat.
- **Smooth** is how much of each step glides to the new value instead of
  jumping there. At 0% it jumps instantly. At 50% it glides for the first half
  of each step and then holds. At 100% it never stops moving.
- **Glide** is the shape of that glide: **Linear**, **Ease in** (starts slow),
  **Ease out** (arrives slowly) or **Ease in and out**.

The picture at the bottom shows the shape these make. Faster Time draws the
steps closer together, from two across at 0.1 Hz to a dense row at audio
rates. It isn't to scale; it's there to show which way you've turned it.
Both Time and Smooth have sockets, so they can be modulated.

Some ways to use it:

- **Noise**: leave it at 1 sample. Scale it with a Math multiply, as it's
  loud, and shape it with a Filter.
- **Sample and hold**: BPM 1/16 with Smooth at 0%, through a **Range** node
  into a filter's Cutoff, for a stepped random filter.
- **Drift**: a few hundred ms with Smooth at 100%, through a narrow **Range**
  into an Oscillator's Frequency or a filter's Cutoff, for slow,
  analogue-style wander.

## Sampler

![The Sampler node](images/sampler.png)

1. Open the menu above the waveform, which has the name of its sound, and pick
   **Audio file…**, for a WAV, AIFF, FLAC, OGG or MP3
   from your computer. **Your sounds** lists what's in your Sounds folder, and
   **Built in** the samples that come with Gallium.
2. Click **Play** to hear it, **Stop** to silence it. Tick **Loop** to repeat it.
   Tick **Play on load** to have it start by itself when the patch opens.
3. **Start** and **End** crop the file; the waveform dims the parts that are cut
   off. Set them with their knobs, or drag the two markers on the waveform
   itself. **Speed** changes playback rate — 2 is an octave up, negative plays it
   backwards, from End. **Volume** sets its level (1 plays it as recorded).

Dragging a marker does exactly what turning its knob would. While a macro
controls Start or End, its marker takes the macro's colour, a band along the
bottom of the waveform shows the macro's range, and dragging the marker slides
that whole range. If a macro is armed, dragging a marker assigns it. A marker
whose input is driven by a cable or MIDI is faded and can't be dragged.

While the sample plays, a white playhead (the line with a triangle at the
bottom) moves across the waveform to show where it's playing, one for each
copy that's sounding (Play, a MIDI note, each Poly voice). To move it, press
on the playhead, or anywhere on the waveform except a marker, and drag. The
sound pauses while you hold it and carries on from wherever you let go. The
playhead stays between Start and End, and moves every copy that's playing to
the same spot. Moving Start or End while it plays doesn't move what's playing,
unless the playhead ends up outside them: past a new Start it jumps to Start,
and past a new End it loops back round (or stops, without Loop). When nothing is playing, dragging the waveform moves the node
as usual.

To play it from the keyboard, wire its **MIDI** socket to a MIDI In. Four more
settings appear:

- **Root** — the key that plays the sample as it is, middle C (C3) to begin
  with. The others play it higher and faster, or lower and slower. Set it to the
  note your sample is of, and every key is in tune. Loading another sample sets
  it back to C3.
- **Poly** — each key gets its own copy, so you can play chords. The box beside
  it then says how many can sound at once, from 1 to 32. After that, the oldest gives way to each new one. Drums and long sounds that play to their end
  use them up quickest.
- **Only while held** — the sample stops when you let go of the key.
- **Retrigger** — every new note starts the sample from the beginning.

Play/Stop and MIDI work independently and can sound at the same time.

A Sampler can also play a recording of your own patch: see below.

### Where your samples are kept

- **In a song**, your DAW's project holds a copy of every sample it plays. Move
  or delete the file you picked, and the song still plays. If you change that
  file, the song keeps the sound it had until you load the file again.
- **In a patch you save**, the sample's copied to your Sounds folder,
  `Documents/Gallium/Sounds`, and the patch holds its name. Your own file is
  never moved or changed, and neither is anything in the Sounds folder: a
  different sound with a name that's taken goes in as "kick 2.wav". To save a
  patch and its sounds as one file for someone else, see
  [Sharing a patch](#sharing-a-patch).
- **A file over 200 MB** isn't copied into your project. The song plays it from
  where it is, so leave it there. Gallium tells you when you load one.

If a sample can't be found, the Sampler says so in red. Click that and pick the file,
and any others that are missing from the same graph
and are in the same folder come back with it.

A patch written by hand names a sample the same way: `"file": "kick.wav"` is a
file beside the patch, or in a folder called `Sounds` there, or in your Sounds
folder. `"file": "Drums/kick.wav"` is one in a folder in any of those.

[Wavetables](#wavetables) are kept the same way, in folders of their own:
`Documents/Gallium/Wavetables`, or `Wavetables` beside the patch. The ones that
come with Gallium are part of it, so a patch just names those.

## Resampling

Resampling is recording a sound you've made, and playing the recording like an
instrument. A recording can do things the sound itself can't: play backwards, slow
down with everything in it, or be cut into pieces. The **11 Resampling** tutorial
turns a note and its reverb around, for the swell you hear before a drop. You can
also put a recording through more nodes and record it again, and each pass adds
something the last one couldn't. That's how a lot of heavy bass is made, and how
the **Resampled Growl** instrument was. There are two ways to do it.

### Resample

![A sound that's been resampled](images/resample.png)

Right-click what makes the sound (a node, its output, or the cable coming out of
it) and choose **Resample**. For the whole patch, right-click **Audio Out**.

Gallium plays that part of the patch by itself, in a fraction of a second, and
puts a **Sampler** in its place that plays the recording: one bar of the last
note you played. The nodes behind it are faded, because they only make the
recording now, and use no CPU. The dashed cable is where it goes in.

- **Change anything behind it** and it's recorded again, with everything that was
  made from it. That goes for macros too when you turn them in Gallium, but not
  when your DAW automates them.
- **Note** and **Length** are the key it's recorded at and for how long, at your
  DAW's tempo. That key plays it back as it is. Lower ones play it slower and
  deeper, higher ones faster and brighter. (There's no Note if no key plays it.)
- **Chords:** it always records one note, even if the Oscillators behind it are
  Poly. Tick **Poly** on the Sampler, and every key you hold plays its own copy of
  the recording. It's ticked for you if what you resampled could play chords. To
  record a whole chord and play it with one key, use Keep that.
- **New take** is there when something random goes into it, like noise. Click it
  until you like what you get.
- **The arrow** beside **Load…** takes the recording out as a WAV file: drag it
  onto your DAW's playlist, or click it to save it somewhere.
- **Delete the nodes behind it**, or unplug them, and the recording stays as it
  was. Its Note is the Sampler's [Root note](#sampler) from then on.

You can wire it up by hand as well. The two sockets on the left edge of a
Sampler's waveform are the left and right of a sound to record; with only the
upper one wired, it's the same on both sides.

Audio In can't be resampled, as Gallium can't play it again by itself. Keep that
can.

### Keep that

![Keep that, with one note picked](images/keep-that.png)

Play something, turn a few knobs, let your DAW automate the rest. When a good bit
goes by, click **Keep that** in the toolbar. It shows the last 30 seconds you
heard, cut up by the notes you played, with long silences left out.

- **Click a note** or a chord to pick it, or drag across several. Drag either edge
  of what's picked to trim it.
- **Play** plays it back. So does double-clicking a note.
- **Make a Sampler** adds a Sampler that plays it, already set to the right key,
  in place of what went into Audio Out. The nodes that made it are still there,
  unplugged. It can take up to a minute. In an effect the Sampler goes underneath
  instead, for you to wire up.
- **Drag out as WAV** puts it on your DAW's playlist or in a folder. Click it
  instead to choose where to save it.

To go further back, change **30 seconds** to anything up to an hour. It counts
from then on, in every Gallium you have. Scroll to move through a long one, and
use − and + (or Ctrl+scroll) to see more or less of it. Up to two minutes is kept
in memory. More goes in a temporary file for each Gallium, about 1.4 GB for an
hour, that's deleted when you close the project.

Gallium starts remembering when you first open its window, and only remembers
what you hear, not what your DAW exports.

### Where recordings are kept

A recording whose nodes are still there isn't saved, but made again when the patch
opens. Any other is kept in your DAW's project: about 1 to 2 MB for every ten
seconds. When you save the patch as a file, it becomes a WAV in your Sounds
folder, named after the patch ("Bass recording.wav").

WAV files you drag out go in `Documents/Gallium/Recordings`. Your DAW plays them
from there, so keep the ones your songs use.

## Envelope

![An Envelope node](images/envelope.png)

An Envelope outputs a signal that goes from 0 up to 1 and back down each time
a note plays. On its own it makes no sound: wire its **Out** to whatever
should follow the note.

- **Fade each note in and out:** Envelope → an Oscillator's **Volume**
  socket. Every note then runs its own copy of the envelope, so chords start
  note by note and each one fades out over the Release after you let go.
- **Fade a whole sound:** Oscillator → Math **Multiply** (A) and Envelope →
  the same Multiply's **B**: one envelope shared by everything through it.
- **Sweep something:** Envelope → a **Range**'s Input sweeps between the
  Range's Min and Max, so with Min 200 and Max 5000 into a Filter's Cutoff,
  the filter opens with every note. Tick the Range's **0-1**, or it takes the
  Envelope's 0 for the middle. To have all this made for you, right-click the knob
  and choose **Add envelope** (see [Moving a knob](#moving-a-knob)).

**Shaping it on the graph.** The graph on the node is drawn to scale, with
the time marked along the bottom, and you shape it by dragging, the way
Serum's envelope works:

| Drag | Sets |
|---|---|
| The **peak** (top) point, left or right | **Attack**: how long it takes to rise from 0 to 1 |
| The **next point**, left or right | **Decay**: how long it then takes to fall to the Sustain level |
| The same point, up or down | **Sustain**: the level (0–100%) it holds for as long as the note is held |
| The **end point**, left or right | **Release**: how long it takes to fall to 0 once the note ends |
| The small **hollow handle** halfway along a stage, up or down | That stage's **curve**: straight in the middle, bowed up or down either side |

- Hold **Shift** while dragging for fine steps.
- **Double-click** a point or handle to put it back to its default.
- Hovering shows the exact value (Sustain also in dB).
- The time scale fits itself to the envelope when you let go.
- A dot rides along the curve while it plays.

The four knobs above the graph set the same values and are handy for
typing an exact time. The Attack, Decay and Release knobs give most of their
turn to 0 to 2 s, where most envelopes are, with each tenfold step taking
the same room (10 ms to 100 ms, 100 ms to 1 s); 2 s to 20 s is the last
stretch. A point whose value comes from a cable or a macro
is dimmed and can't be dragged.

Each stage takes exactly its time: a 300 ms Release reaches silence 300 ms
after you let go, whatever level it starts from. Times go from 0 to 20
seconds. By default Decay and Release bow downward, falling quickly and then
settling the way most synths' envelopes do, and Attack is a straight line.

**What starts it:** wire its **MIDI** socket to a MIDI In, and every note
starts it. Each new key restarts it from wherever it is, so playing quickly
never clicks back down to 0; letting go of one key of a chord never restarts
it. Untick **Restart on each note** to have it start with the first key and
run until every key is up, one sweep for a whole chord. To trigger it from
something else, connect a signal to **Gate**: it counts as a note held for
as long as that signal is sounding, so an oscillator, a sampler or the audio
input can all trigger it. Both can be used at once.

In the text view its curves are `attackcurve`, `decaycurve` and
`releasecurve`, from −1 (bowed down) to 1 (bowed up), and the switch is
`restart`.

## Visualizer

![The three visualizer modes](images/visualizer.png)

Wire any signal into **Left** (and **Right**), then pick a tab:

- **Scope** — the waveform over time. **Window** sets how much time is shown.
- **Spectrum** — level against frequency. **Resolution** trades speed for detail.
- **Vector** — Left against Right, for checking stereo width and phase.

Each mode has an **Update** knob for its refresh rate and a range knob for
zoom. Drag the grip in the bottom-right corner to resize the node.

## Feedback loops

Wiring a node's output back into an earlier node is fine as long as the loop
goes through a **Delay** or a **Feedback** node. Any other loop mutes the audio until
you break it, and Gallium says so at the top of the canvas. The loop is exactly as
long as the Delay's time, down to about 1.3 ms. For an echo, or a comb filter shorter
than that, there's no need for one: the Feedback node has its feedback built in.

A loop that makes the sound louder each time round runs away: it soon gets
louder than anything should be. If Audio Out goes 40 dB over full scale, Gallium
silences it, says so, and empties the loop, so it starts again from nothing. Turn the
loop's level down to stop it happening again.

## Text view

![The text view](images/text-view.png)

Click the **Text** side of the toggle to see the graph you're in as JSON. Edit it,
or paste in a patch someone shared, then click **Save and apply**. If the text has a mistake, the error is shown and nothing changes.

Nodes that were already there stay where you put them, and new ones find a free
place beside what they're wired to. A whole new patch is laid out from left to
right.

A patch looks like this:

```json
{
  "nodes": [
    { "id": "midi-1", "type": "MidiIn", "properties": { "channel": 0, "low": 0, "high": 127, "transpose": 0 } },
    { "id": "osc-1", "type": "Oscillator", "properties": { "waveform": "saw", "poly": true } },
    { "id": "filter-1", "type": "Filter", "properties": { "filtertype": "lowpass", "cutoff": 1200, "resonance": 1.5 } },
    { "id": "out-1", "type": "AudioOutput" }
  ],
  "connections": [
    { "from": "midi-1.MIDI", "to": "osc-1.MIDI" },
    { "from": "osc-1.Out", "to": "filter-1.Audio In" },
    { "from": "filter-1.Out", "to": "out-1.Left" },
    { "from": "filter-1.Out", "to": "out-1.Right" }
  ],
  "macros": [
    { "id": "macro-1", "name": "Cutoff", "color": "#4fa3e0", "value": 0.5,
      "targets": [ { "node": "filter-1", "input": "Cutoff", "min": 200, "max": 6000 } ] }
  ]
}
```

Any input can be set in `properties` by its name in lowercase without spaces
(`"Audio In"` becomes `audioin`), to a number or one of the MIDI values above.
`"off": true` is a node that's [turned off](#turning-a-node-off), except that a
Subgraph's is `"bypass": true`.
A MIDI socket is only ever connected, like `"midi-1.MIDI"` to `"osc-1.MIDI"`
above; connecting a MIDI output anywhere else (or anything else to a MIDI
socket) is reported as a mistake.
The full list of node properties is in the
[development notes](../dev/NOTES_BY_CLAUDE.md#node-types-and-their-properties).

## Saving and loading

Your DAW saves the whole patch with your project automatically, including where
every node sits.

To save to a file, use **Save ▸ Save project…**. It starts in your patches
folder, `Documents/Gallium/Patches`, and writes the patch twice, side by side:
as one `.json` file, and as a folder with a separate file for each subgraph.
The patch then goes by the name you saved it under.
**Load** opens either one, a single subgraph file, or a patch from an older
version of Gallium. **New** starts again from the starter synth, or whatever
you've chosen in [Settings](#settings).

Audio files the patch plays go in your Sounds folder, and the patch names them. See
[Where your samples are kept](#where-your-samples-are-kept).

### Sharing a patch

**Save ▸ Save one file to share…** writes the patch and every sound it plays as
one `.galliumpack` file. Whoever you send it to drops it on Gallium's window, or
picks it with **Load**, and it opens. When they save it, it goes in their own
patches folder and its sounds in their Sounds folder. (Gallium 0.1.4 and older add
it as a pack, and say if it needs a newer version.)

### Patches

![The patch browser](images/patch-browser.png)

**Patches** in the toolbar opens the patch browser:

- **Instruments** and **Effects** are the demo patches built into Gallium, from
  a grand piano, an organ and an acid bass to a drum machine that plays itself
  and a vocoder, each with its own macros. See
  [the demos' guide](../../demos/README.md) for what each one shows.
- **Tutorials** are twelve small patches to learn from, each explained by
  comments on the canvas. Start with **1 First Sound** and work down.
- **Your patches** are the patches saved in your patches folder. **Open
  folder** shows it, so you can add or tidy patches there.
- **Packs** are sets of patches you've added, each with its own name. See
  [Packs](#packs) below.

Click a patch to load it. The browser stays open, so you can play one, click
the next and play that; the up and down arrow keys step through the list too.
To find one, type into **Search patches** (or just start typing): it looks
through every list and pack, by name and description, and shows which one each
match is from. Enter loads the first match; Escape clears the search.
Loading is undoable like any edit, so Ctrl+Z brings back what you had.

### Packs

A pack is a set of patches in one file, ending in `.galliumpack`. To add one,
drop the file anywhere on Gallium's window, or click **Add a pack…** at the
bottom of the patch browser and pick it. You don't need to unzip anything. A
file can hold several packs, and adds them all.

**Load** takes a pack too, and so does the packs folder itself: a pack file you
put in there is added when you next open the patch browser, and then moved to
**Added pack files** beside your packs. If your DAW won't let you drop files on
plugins (on Windows, one that runs as administrator won't), use one of those.

If you already have another version of the pack, or have changed its patches,
Gallium asks before replacing it. The old copy goes to the Recycle Bin (the
Trash on macOS), so your changes aren't lost. Two packs with the same name by
different people can both stay: the second gets its maker's name in brackets.

Each pack then has its own list in the patch browser, sorted into groups the
way its maker arranged them. Loading a patch from a pack never changes the
pack: **Save** makes a new file in your own patches folder.

With a pack's list open, **This pack…** can:

- **Open its folder**: a pack is an ordinary folder in `Documents/Gallium/Packs`,
  so you can add, replace, rename or delete patches in it.
- **Save as a pack file…**: writes the pack, with any changes, to a new
  `.galliumpack` file to share or back up.
- **Remove this pack…**: moves the pack's folder to the Recycle Bin (or Trash).

**Making your own.** Put patches in a folder in `Documents/Gallium/Packs` and
it's a pack, named after the folder; patches in folders inside it are listed
under those folders' names. **Save as a pack file…** turns it into a file.
The sounds its patches play come along, whether they're in the pack's folder or in
your Sounds folder, and Gallium tells you if one is missing.

To add an author, a link, descriptions and an order, put a text file called
`pack.json` in the folder:

```json
{
  "format": "gallium-pack",
  "version": 1,
  "name": "Night Bus",
  "author": "Your name",
  "website": "https://example.com/you",
  "description": "Slow, foggy patches for the way home.",
  "packversion": "1.0",
  "patches": [
    { "file": "Bass/Last Stop.json", "category": "Bass", "description": "A low hum that opens as you hold it." }
  ]
}
```

Everything but `format` and `version` can be left out, and patches it doesn't
mention are still listed. `website` is shown as a link above the patches; it
has to start with `https://`.

A pack can bring [wavetables](#wavetables) for its patches: WAV files in a folder
called `Wavetables` in it. They're also listed when you choose a wavetable, below
your own. To describe them, add `"wavetables"` to `pack.json`, with the same
things about each as `"patches"` has.

## Subgraphs

A subgraph is a graph used as a node: build something once — a filter section,
a vocoder band — and drop it into any patch as often as you like.

![Two Tone Shaper subgraph nodes: one linked to the saved graph, one modified](images/subgraph-nodes.png)

**Make one:** right-click the canvas and choose **Subgraphs ▸ New graph…**, then
give it a name. It starts with a Graph Input wired to a Graph Output, so it
passes sound straight through. Click **Open** on the node to go inside and
build it.

**Inputs, outputs and knobs** come from inside the graph:

- each **Graph Input** node becomes an input on the subgraph node, named by its
  **Name** box, with **Default** as its value when nothing is plugged in. Set
  its **Carries** to **MIDI** and it becomes a MIDI socket instead: wire a MIDI
  In to it outside, and the Graph Input passes those notes to the MIDI sockets
  inside, so a subgraph can be a whole instrument;
- each **Graph Output** node becomes an output;
- each **macro** inside becomes a knob on the node, in the macro's colour.
  Turn it, wire a signal into its dot, or link a macro from the outer graph.

**Order** on a Graph Input or Output sets where its socket sits on the node.
Only the top-level graph can have an Audio Out.

**Turned off** with the switch in its title bar, a subgraph passes sound straight
through: each input goes out of the output in the same position (the first input out
of the first output, and so on), with a short crossfade. What's inside keeps
running, so a reverb's tail is still there when you turn it back on.

![Inside a subgraph](images/subgraph-inside.png)

**Reuse:** **Save ▸ Save graph…** saves the subgraph by name. It then appears
under **Subgraphs ▸ Existing graph** for placing again. Every node placed from
a saved graph is *linked*: they share the same design, while each keeps its own
knob settings and makes its own sound.

**Editing a linked node** changes only that one: it becomes a *modified* copy
and the others stay as they were. Then, from the **Save** menu:

![The Save menu inside a modified subgraph](images/save-menu.png)


- **Save Changes as a New graph…** keeps your edit under a new name (a saved
  graph never changes, so the original keeps its name);
- **Use this graph everywhere "…" is used** switches every node using the
  original over to your new version, keeping their knob settings and cables;
- **Revert to saved graph** throws the edit away.

**Getting around:**

![The graph explorer](images/explorer.png)

- The **graph explorer** on the left shows which graphs are inside which.
  Click one to open it; right-click to rename, save, revert, export or delete.
  **Saved graphs** at the bottom lists your library and how often each is used.
- The **breadcrumb** at the top takes you back up.
- **Save ▸ Export this graph to a file…** saves one subgraph on its own, and
  **Subgraphs ▸ From file…** brings it into another patch.

## Settings

Click **Settings** at the top right. The settings are grouped into tabs
down the left: **Appearance**, **Navigation**, **Editing**, **Files** and
**About**.
Changes apply as you make them and are kept for every project and every
instance of Gallium on your computer. **Reset** at the bottom puts the
open tab's settings back to their defaults (Appearance keeps your skin).

![The Settings window](images/settings.png)

**Appearance**

| Setting | Default | What it does |
|---|---|---|
| **Skin** | Dark | How Gallium looks; see [Skins](#skins). |
| **Interface size** | 100% | How big Gallium's window and everything in it are drawn, from 75% to 200%. The window grows or shrinks with it, up to the size of your screen. |
| **Cables with a signal** | Light up and show it moving | Cables light up and meter their level (see [Building a patch](#building-a-patch)). **Light up** keeps the glow and meter colours without the travelling dots; **Stay the same** draws every cable alike. |
| **Cable thickness** | 100% | How thick cables are drawn, from 50% to 300% of the skin's own cable width. |
| **Logo behind canvas** | Off | Shows Gallium's logo very faintly in the middle of the canvas, up to 10%; around 2.5% is barely there. It stays in place as you pan and zoom, and takes the skin's text colour. |
| **Show tooltips** | On | Shows a short explanation when you hover over a control. |

**Navigation**

| Setting | Default | What it does |
|---|---|---|
| **Scroll wheel** | Trackpad pans, mouse wheel zooms | What scrolling does on the canvas. The default tells a trackpad from a mouse wheel: two fingers on a trackpad move around, and a wheel zooms. **Always zooms** and **Always pans** do one or the other whatever you scroll with. Except on Always zooms, Ctrl+scroll (Cmd+scroll on macOS) zooms. Pinching a trackpad always zooms. macOS tells trackpads apart reliably; on Windows and Linux, Gallium goes by how the scrolling moves, so if it guesses wrong for your mouse or trackpad, pick one of the other two. |
| **Zoom speed** | 100% | How far each scroll step zooms. |
| **Zoom smoothness** | 75% | 0% jumps straight to the new zoom; 100% glides there over 0.6 seconds. Whatever the setting, the point under the cursor stays under it. |
| **Zoom curve** | Ease in and out | How the zoom moves toward where you've scrolled: **Ease in and out** starts and stops gently, **Ease out** starts quickly and settles gently, **Linear** moves at a steady rate. |
| **Invert zoom direction** | Off | Scrolling up zooms out instead of in. |
| **Simplify nodes when zoomed out** | On | Zoomed out below 45%, each node is drawn as a block with its name, so a big patch reads as a map. Off: nodes keep all their controls at every zoom. |

**Editing**

| Setting | Default | What it does |
|---|---|---|
| **New patches start with** | The starter synth | What **New** starts with, and Gallium when you add it to a track: the starter synth, **An empty patch** (just an Audio Out; in Gallium FX this choice is **Audio In to Audio Out**, an Audio In wired to it, so sound passes through, which is also what the starter synth means there), or **Choose a patch…** to start from one of your own. Starting from your patch doesn't change its file: **Save** makes a new one. If the patch has gone, Gallium starts with the starter synth and says so. Projects that already have a Gallium patch open with their own. |
| **Back up your work** | Every 5 minutes | While Gallium's window is open, a changed patch is backed up this often, and once more when you close the window. See below. |
| **Snap nodes to the grid when dragging** | Off | Dragged nodes land on a 16-pixel grid. A group keeps its spacing. |
| **Ask before deleting nodes and macros** | On | Turn off to delete straight away. Ctrl+Z (Cmd+Z) brings a deleted node or macro back either way. |
| **Show the graph explorer when Gallium opens** | On | Whether the explorer starts open. **Graphs** still shows or hides it. |

**Files** shows where Gallium keeps your files, with a button to open
each. **Change…** keeps your patches, packs, sounds, wavetables, skins or backups in another
folder instead (one that's synced or backed up, say) or goes back to the
default. Gallium then offers to move what's in the old folder across;
if you leave them, they stay where they are, and Gallium won't list
them. (Patches still find sounds and wavetables you leave behind.)

| What | Where, unless you change it |
|---|---|
| Your patches | `Documents/Gallium/Patches` |
| Your packs | `Documents/Gallium/Packs` |
| Your sounds | `Documents/Gallium/Sounds` |
| Your wavetables | `Documents/Gallium/Wavetables` |
| Your skins | `Documents/Gallium/Skins` |
| Backups | `Documents/Gallium/Autosave` |
| WAV files dragged out of Gallium | `Documents/Gallium/Recordings` (always) |
| Settings | `Gallium.settings`, in `%APPDATA%\Gallium` on Windows, `~/Library/Application Support/Gallium` on macOS, and `~/.config/Gallium` on Linux |

**Backups.** If Gallium or your DAW crashes, or you lose work some other
way, open **Load** and pick a backup from `Documents/Gallium/Autosave`
(**Open folder** in the Files tab shows it). Each is named after the
project, with the date and time. Backups are only written when the patch
has changed, never touch your own files, and are deleted after two weeks
(only the newest 200 are kept).

**About** (also opened by the logo at the left of the toolbar) shows
which version of Gallium you have and what it's running
in (VST3 in your DAW, say, or the standalone app). **Copy version info**
copies that, for a bug report. Below are links to this manual, what's new,
the latest version, reporting a bug (with your version filled in), Gallium's
Ko-fi page, and the license.

**New versions.** When there's a newer Gallium, a line at the top of the window
says so. **See what's new** opens its page in your web browser, and **Not now** puts
the line away until the version after that. Gallium never downloads or installs
anything by itself. To find out, it asks GitHub, where Gallium is kept, for the number
of the latest version, once a week at most and only while its window is open. That
request says nothing about you or your music; like any website, GitHub can see the
internet address it came from. It's the only thing Gallium ever does online by itself.
Untick **Tell me when there's a new version** in the About tab and it doesn't.

## Skins

Open **Settings** and pick a **Skin** to change how Gallium looks. There
are 16 built-in skins: Dark, Midnight, Light, Classic and Neon, plus
eleven more under **More skins** at the bottom of the list (Arcade,
Blueprint, Candy, DAWdle, Ember, Forest, Hardware, Monochrome, Paper,
Synthwave and Terminal). You can also make your own: **Duplicate…** saves a copy of the current skin
as a file you can edit, and Gallium updates as you save it. Skins change
colours, the font and how controls are drawn, never where anything is.

![Four of the built-in skins](images/skins.png)

To use a skin someone sent you, click **Install…** in Settings.
[Skins](SKINS.md) covers making and sharing skins, and lists every setting.
