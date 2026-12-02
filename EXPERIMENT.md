# Experiment: playing once per note

Rough prototypes of three ways to make sound play once per note, all
available together. Not meant to be kept as is.

| Tool | What plays per note | Good for |
|---|---|---|
| **Volume socket** on the Oscillator | Just its volume: an Envelope wired straight in runs one copy per note | The quickest plucks and pads |
| **Voice box** on the canvas | Every node inside the box | Per-note filters and anything else, visible on the canvas |
| **Once per note** on a Subgraph node | Everything inside the subgraph | A reusable voice you can drop into other patches |

Outside all of these, a node runs once and is shared by every note (a
filter after the Oscillator, a Delay, an LFO).

## What to try

- **New** opens a starter synth: MIDI In → Oscillator (Poly on) → Audio Out,
  with an Envelope in the Oscillator's **Volume** socket. A strummed chord
  starts string by string, and each note fades out over the Envelope's
  Release after you let go.
- **Voice box:** right-click empty canvas → **Voice Box** (or **Voice Box
  Around Selection**). Drag nodes in or out by their top-left corner. Drag
  the header to move it with its nodes, the bottom-right corner to resize.
  Click "16 voices ▾" or right-click the header for voices and delete.
- **Per-note subgraph:** tick **Once per note** on a Subgraph node and pick
  its voices. Give it a MIDI Graph Input inside and wire your MIDI In to it.
- **Envelope → Restart on each note** (on by default). Off, a shared
  envelope starts with the first key and runs until every key is up -- one
  sweep for a whole chord.

Things to try:
- Per-note filter pluck in a voice box: Oscillator → Filter → Multiply ←
  Envelope, Envelope → Range (200 to 4000) → Filter Cutoff, all in the box.
- The same with the Filter dragged outside the box: one shared filter.
- Together: an Oscillator in a voice box whose Volume comes from an
  Envelope outside the box -- each note still gets its own envelope.

## How it behaves

- Volume: only an Envelope wired **straight** in runs per note. Through a
  Range or Math node first, it's one shared envelope again. Anything else
  in Volume just sets the level.
- Cables leaving a voice box or a per-note subgraph carry every note added
  together; a value leaving one follows the newest note. Signals coming in
  are shared by every note.
- A note keeps sounding while anything in it is still releasing (an
  Envelope, or an Oscillator's own Volume envelope); otherwise it stops
  when you let go.
- Some nodes always run once wherever they sit: MIDI In, Audio In/Out,
  Visualizer, Graph Input/Output, and Subgraph nodes (a per-note subgraph
  inside a voice box is per note on its own).
- A voice box inside a per-note subgraph adds nothing: all of it is per
  note already.
- Inside a voice box or a per-note subgraph, each voice plays one note, so
  the Oscillator's and Sampler's Poly switches don't matter there.

## Rough edges (it's a prototype)

- Poly switches still show inside a voice box.
- The Sampler has no Volume socket; Volume has no slider.
- A new voice box can land under nodes and hide its header.
- Changing what's in a box or a per-note subgraph restarts notes playing.
- A Sampler playing per note doesn't move its playhead on screen.
- Old patches aren't upgraded to any of these.

Also: the Envelope no longer restarts when you let go of one key of a chord.
