# Experiment: Volume socket and per-note subgraphs

A rough prototype for comparing ways to make sounds play once per note.
Not meant to be kept as is.

## What to try

- **New** opens a starter synth: MIDI In → Oscillator (Poly on) → Audio Out,
  with an Envelope wired into the Oscillator's new **Volume** socket. Every
  note runs its own copy of that Envelope: a strummed chord starts string by
  string, and each note fades out over the Envelope's Release after you let
  go.
- **Volume** with anything else wired in (an LFO, a Constant) just sets the
  level. Unwired, it's 1 (full).
- **Envelope → "Restart on each note"** (on by default). Off, a shared
  envelope starts with the first key and runs until every key is up -- one
  sweep for a whole chord, useful for a filter after the Oscillator.
- **Per-note subgraph:** a Subgraph node has a **Once per note** switch and a
  voice count. Switched on, everything inside it plays once per note. Give it
  a MIDI Graph Input inside, wire your MIDI In to that socket, and put the
  Oscillator, Filter and Envelope inside. That's how to get a per-note filter
  sweep in this version. Its status line shows how many voices are playing.

Things to try:
- A plucky chord: the starter patch, with a short Decay and Sustain at 0.
- One shared filter: starter patch → Filter → Audio Out, with a second
  Envelope (Restart off) → Range → Cutoff.
- A per-note filter pluck: New Graph with a MIDI Graph Input, Oscillator →
  Filter → Math Multiply ← Envelope, Envelope → Range → Filter Cutoff, then
  tick Once per note on its node.

## How it behaves

- Only an Envelope wired **straight** into Volume runs per note. Through a
  Range or a Math node first, it's one shared envelope again.
- A per-note subgraph's Graph Inputs are shared by every note; its Graph
  Outputs carry every note added together (a value output follows the
  newest note). Subgraphs nested inside one aren't per note.
- The MIDI In's value outputs (Pitch, Velocity, ...) don't reach a per-note
  subgraph per note; use the MIDI socket.

## Rough edges (it's a prototype)

- The Sampler has no Volume socket yet.
- Volume has a socket but no slider on the Oscillator.
- Changing a per-note subgraph's insides restarts the notes playing.
- A Sampler inside a per-note subgraph doesn't move its playhead on screen.
- Envelope "Restart on each note" sits at the bottom of the node.

Also in this branch (not specific to this design): the Envelope no longer
restarts when you let go of one key of a chord.
