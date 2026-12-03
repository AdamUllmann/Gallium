# Tessellate — prog, jazz harmony and odd meters, all Gallium

**Tessellate** is a prog / electronic piece at 140 BPM, centred on E. It moves
through 7/8, 4/4 and 5/4, with polymeters running underneath, extended jazz
chords, a metal section, and a lead that sings in quarter tones. It runs 2:15
and uses **13 Gallium instances**: 7 instruments and 6 effects, including the
master. Hear it first: [Tessellate (preview).mp3](Tessellate%20(preview).mp3).

## The piece

| Section | Meter | What happens |
|---|---|---|
| **Glass** | 7/8 (2+2+3) | Electric piano on the 2+2+3. The plucked Strings run a five-note figure in 16ths, so it lands somewhere new in every 14-sixteenth bar. Em9 · Cmaj9♯11 · Am11 · B7alt · Gmaj9/D · C♯m7♭5 · Cmaj7♯11 · B7sus♭9 |
| **Bloom** | 4/4 | A cycle of major-ninth chords a minor third apart (Emaj9 · Gmaj9 · B♭maj9♯11 · D♭maj9), then a long jazz turnaround home to E minor-major 9. Kick and bass follow a 7-sixteenth cycle, and the Strings a 3-sixteenth one, both against the 4/4. The lead sings softly |
| **Iron** | 7/8 | The metal: double-tracked guitars chug a low-E riff, the kick doubles every chug, and a china marks the bars. From bar 9 the lead wails in E Bayati, a maqam whose second note sits a quarter tone between F and F♯ |
| **Fracture** | 5/4 | Half-time. The guitars loop a 9-sixteenth figure against the 20-sixteenth bar, under a dark E–F–B–C cluster, and the lead cries in quarter tones |
| **Ascension** | 4/4 | The climax: tremolo-picked guitar wall, double kick, Strings in sextuplets against the 16th-note double kick. The lead soars and reaches E major through a neutral third: a quarter tone below G♯, resolving up |
| **Afterlight · Coda** | 7/8 → 4/4 | Glass returns, gentler, and the piece ends on E major |

## The instances

| | Patch | What it is |
|---|---|---|
| Instrument | `Tessellate Drums` | Gallium's Drum Kit, driven harder with a tighter kick |
| Instrument | `Tessellate Bass` | Saw and square over a clean sine sub. Velocity is everything: soft is round, hard is bright and torn |
| Instrument | `Tessellate Guitars` | Two players hard left and right, each through two gain stages and a cabinet. Softer notes are palm-muted (darker) |
| Instrument | `Tessellate Strings` | Plucked strings modelled with feedback (Karplus-Strong), 14 voices, in a stereo field of echoes that cross-feed each other |
| Instrument | `Tessellate Keys` | An electric piano: a sine, a bell-like tine that dies fast, a bark when played hard, and stereo tremolo |
| Instrument | `Tessellate Pad` | Two saws pulled left and right, plus a triangle an octave up tuned 14 cents wide so it shimmers |
| Instrument | `Tessellate Lead` | A singing lead: every note scoops into pitch, vibrato grows into long notes, and grit rises with the cube of velocity. **Quarter-tone lane**: any note from 96 up (C8 in FL's piano roll) plays 36 semitones lower, a quarter tone sharp |
| Effect | `Tessellate Drum Crush` | Compression with a smashed parallel copy underneath |
| Effect | `Tessellate Grit Bus` | Glue and saturation for bass and guitars together |
| Effect | `Tessellate Hall of Mirrors` | The soundstage: four feedback echoes at prime-numbered times, two per side. Each side leaks into the other and drifts slowly, then allpasses smear the result. Fully wet, for a send |
| Effect | `Tessellate Cathedral` | A long, dark hall, fully wet, for a send |
| Effect | `Tessellate Echo` | Dotted-eighth ping-pong, saturated on every repeat, fully wet, for a send |
| Effect | `Tessellate Master` | Low cut, a little air, glue compression, a soft limiter |

The balance is built into the patches, so **every mixer fader stays at 0 dB**.
Each patch has a **Volume** macro (middle = the mixed level), plus macros for its
main sound controls.

## Setting it up in FL Studio

You need both **Gallium** (the instrument) and **Gallium FX** (the effect). See
[Afterglow's README](../Afterglow/README.md#1-build-both-gallium-plugins) for
building both. Copy everything in `Patches` into `Documents\Gallium\Patches` to see
these patches under **Your patches** in the Patches browser.

1. Start a new project and set the **tempo to 140** before loading the patches.
2. **Channel rack**: add **Gallium** 7 times. Name the channels Drums, Bass,
   Guitars, Strings, Keys, Pad and Lead, and load each one's `Tessellate …` patch.
3. **Notes**: in Pattern 1, open each channel's piano roll and use **File → Import
   MIDI file** to load the matching file from `MIDI`. In the import dialog, tick
   **Import time signatures** so the grid follows the 7/8, 4/4 and 5/4 sections.
   Each file is the whole part.
4. **Playlist**: put Pattern 1 at bar 1.
5. **Mixer**: set each channel's **Track** number to its insert, then route:

| Insert | Name | Gallium FX patch | Goes to | Sends (send level) |
|---|---|---|---|---|
| 1 | Drums | — | 8 Drum Crush | |
| 2 | Bass | — | 9 Grit Bus | |
| 3 | Guitars | — | 9 Grit Bus | 11 Cathedral (−16 dB) |
| 4 | Strings | — | Master | 10 Hall of Mirrors (−6 dB), 11 Cathedral (−12 dB) |
| 5 | Keys | — | Master | 10 Hall of Mirrors (−10 dB), 11 Cathedral (−12 dB) |
| 6 | Pad | — | Master | 11 Cathedral (−10 dB) |
| 7 | Lead | — | Master | 10 Hall of Mirrors (−12 dB), 11 Cathedral (−12 dB), 12 Echo (−10 dB) |
| 8 | Drum Crush | `Tessellate Drum Crush` | Master | |
| 9 | Grit Bus | `Tessellate Grit Bus` | Master | |
| 10 | Hall of Mirrors | `Tessellate Hall of Mirrors` | Master | |
| 11 | Cathedral | `Tessellate Cathedral` | Master | |
| 12 | Echo | `Tessellate Echo` | Master | |
| Master | | `Tessellate Master` | | |

To route an insert: select it, right-click the arrow at the bottom of its main
destination, and choose **Route to this track only**. To add a send, left-click the
arrow on the send's insert, then turn the new route's knob down to the send level;
FL's hint bar shows the dB.

Then save it as an FL Studio project. The project keeps each Gallium's whole patch
inside it.

## Things to try

- **Tessellate Lead → Quarter Tone**: sets how far the quarter-tone lane is
  detuned, from 0 to a full semitone. Scoop and Vibrato set how vocal it sounds.
- **Tessellate Strings → Spread and Space**: how far the strings' echoes reach
  across the stereo field.
- **Tessellate Hall of Mirrors → Feedback and Drift**: from a tight room to a
  shimmering corridor.
- **Tessellate Guitars → Gain and Palm Mute**: crunch to full metal.
