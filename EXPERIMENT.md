# Experiment: voice box

A rough prototype for comparing ways to make sounds play once per note.
Not meant to be kept as is.

## What to try

- **New** opens a starter synth whose Oscillator, Envelope and Multiply sit
  in a **voice box**: each key you press gets its own copy of them, so a
  strummed chord starts string by string and every note fades out over the
  Envelope's Release after you let go.
- **Add a voice box:** right-click empty canvas → **Voice Box**. With nodes
  selected, it's **Voice Box Around Selection**.
- **Put a node in or take it out:** drag it so its top-left corner is inside
  or outside the box. Inside plays once per note; outside runs once.
- **Move the box** by its header (the nodes in it come along), **resize** it
  from its bottom-right corner.
- **Voices:** click "16 voices ▾" in the header, or right-click the header.
  That menu also deletes the box (its nodes stay).
- The header shows how many voices are playing.

Things to try:
- A per-note filter pluck: Envelope → Range (200 to 4000) → Filter Cutoff,
  with the Filter inside the box.
- One shared filter: the same Filter dragged outside the box, after it.
- An LFO or knob from outside the box into something inside: every note
  gets the same value.

## How it behaves

- Cables leaving the box carry every note added together. A value leaving
  the box (say an Envelope's Out going to something outside) follows the
  newest note.
- A note keeps sounding until every Envelope in the box has finished
  releasing; with no Envelope in the box it stops when you let go.
- Some nodes always run once wherever they sit: MIDI In, Audio In/Out,
  Visualizer, Graph Input/Output and Subgraph nodes.
- The MIDI In's value outputs (Pitch, Velocity, Note, ...) give each note
  its own values when they go into the box.
- Settings that aren't knobs (a waveform, a filter type) reach the voices
  within about a tenth of a second.

## Rough edges (it's a prototype)

- The Oscillator's and Sampler's **Poly** switches still show, but do
  nothing inside a box (each voice plays one note). Old patches that use
  Poly aren't upgraded into a box.
- A Sampler inside a box doesn't move its playhead on screen.
- A new box can land under nodes and hide its header; move the nodes off it.
- Changing what's in a box restarts the notes that are playing.
- The Envelope's dot follows the newest note.

Also in this branch (not specific to the voice box): the Envelope no longer
restarts when you let go of one key of a chord.
