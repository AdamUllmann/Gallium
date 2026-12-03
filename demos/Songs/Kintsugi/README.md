# Kintsugi — warm math rock, Japanese fusion, and a crack of weight

*Kintsugi* is the Japanese art of mending broken pottery with gold. In this piece,
warm tapped guitars and Japanese fusion harmony break into a brutal low-tuned riff,
then come back together, a key higher, as the gold. It runs at 128 BPM for 2:25 and
uses **13 Gallium instances**: 7 instruments and 6 effects. Hear it first:
[Kintsugi (preview).mp3](Kintsugi%20(preview).mp3).

## The piece

| Section | Key / meter | What happens |
|---|---|---|
| **Lacquer** | E♭, 4/4 | Tapped clean guitars alone, then the bass, keys and a light kit. The Royal Road progression (A♭maj7 · B♭7 · Gm7 · Cm9) turns home through Fm9 · B♭13sus |
| **Thread** | E♭, 4/4 with a 7/8 bar | The lead sings over a "Just the Two of Us" progression (A♭maj7 · G7alt · Cm9 · B♭m9 E♭7). The second time it detours through Am7♭5 · D7♭9 and a G♭7♯11 tritone substitute. The bass walks underneath, and a tom fill trips over the 7/8 bar |
| **Silk** | D♭ → F minor, 4/4 | The bass takes the melody: D♭maj9 · C7alt · Fm9 · E♭m9 A♭13 · G♭13. The guitars roll chords like a harp, and brushes-style rimshots keep time |
| **Tap** | 7/8 | Guitar and bass in unison on a math-rock lick, D♭maj7♯11 against C7alt |
| **Shatter** | F, 4/4 | The weight. Two low-tuned guitars on an F1 pedal play a 23-sixteenth riff that cycles against the 4/4. The kick doubles every chug, and the snare holds beat 3. Stabs are a ♭2 cluster and a tritone. Halfway, the riff tightens to a 13-sixteenth cycle and a clean guitar rings harmonics far above |
| **Gold** | E, 4/4 | Everything returns a half step up, the classic fusion lift: a new melody over the Royal Road in E. Next comes the Thread changes and their melody, with the heavy guitars as a wall underneath. It ends on ♭VI · ♭VII · I (Cmaj7♯11 · D6/9 · Emaj9) |
| **Seam** | E, 7/8 | The tapped guitars fade between Emaj9 and Cmaj7♯11 |

## The instances

| | Patch | What it is |
|---|---|---|
| Instrument | `Kintsugi Drums` | Gallium's Drum Kit, dark and dry. Played like a person: ghost notes, ride, rims and toms, almost no hi-hat |
| Instrument | `Kintsugi Bass` | Fingerstyle bass: a modelled plucked string with a clean sine underneath |
| Instrument | `Kintsugi Clean Guitars` | Warm clean electric for tapping. Plucked strings whose top end fades as they ring, the way real strings do, so there's no harsh twang. Two "players" spread left and right |
| Instrument | `Kintsugi Heavy Guitars` | Two low-tuned rhythm guitars, hard left and right. The lows are cut before two brutal gain stages, then a cabinet with a low-mid growl. Softer notes sit back in the mix |
| Instrument | `Kintsugi Keys` | A warm electric piano with slow stereo tremolo |
| Instrument | `Kintsugi Strings Pad` | A string section: three detuned saws, darkened, with a bowed attack and vibrato |
| Instrument | `Kintsugi Lead` | Like a wind synth: a breathy tone that opens up as you play harder. Each note slides in slightly from below, and vibrato blooms on long notes |
| Effect | `Kintsugi Drum Glue` | Compression, tape-style saturation, the top rolled off |
| Effect | `Kintsugi Low Bus` | Bass and heavy guitars glued so the riff hits as one |
| Effect | `Kintsugi Room` | A short, warm wooden room. Fully wet, for a send |
| Effect | `Kintsugi Hall` | A big, soft hall. Fully wet, for a send |
| Effect | `Kintsugi Tape Echo` | Dotted-eighth ping-pong, wobbling and darker each repeat. Fully wet, for a send |
| Effect | `Kintsugi Master` | Low cut, a little low-mid warmth, glue compression, a soft limiter |

The balance is built into the patches, so **every mixer fader stays at 0 dB**.

## Setting it up in FL Studio

You need **Gallium** and **Gallium FX**; see
[Afterglow's README](../Afterglow/README.md#1-build-both-gallium-plugins). Copy
`Patches` into `Documents\Gallium\Patches` to see these under **Your patches**.

1. Set the **tempo to 128** before loading the patches.
2. **Channel rack**: add **Gallium** 7 times. Name the channels Drums, Bass, Clean
   Guitars, Heavy Guitars, Keys, Strings Pad and Lead, and load each one's
   `Kintsugi …` patch.
3. **Notes**: in Pattern 1, use each channel's piano roll **File → Import MIDI
   file** with its file from `MIDI`. Tick **Import time signatures**. Put Pattern 1
   at bar 1 in the Playlist.
4. **Mixer**: set each channel's **Track** number, then route:

| Insert | Name | Gallium FX patch | Goes to | Sends (send level) |
|---|---|---|---|---|
| 1 | Drums | — | 8 Drum Glue | 10 Room (−14 dB) |
| 2 | Bass | — | 9 Low Bus | |
| 3 | Clean Guitars | — | Master | 10 Room (−10 dB), 11 Hall (−14 dB) |
| 4 | Heavy Guitars | — | 9 Low Bus | |
| 5 | Keys | — | Master | 10 Room (−10 dB) |
| 6 | Strings Pad | — | Master | 11 Hall (−8 dB) |
| 7 | Lead | — | Master | 11 Hall (−10 dB), 12 Tape Echo (−12 dB) |
| 8 | Drum Glue | `Kintsugi Drum Glue` | Master | |
| 9 | Low Bus | `Kintsugi Low Bus` | Master | |
| 10 | Room | `Kintsugi Room` | Master | |
| 11 | Hall | `Kintsugi Hall` | Master | |
| 12 | Tape Echo | `Kintsugi Tape Echo` | Master | |
| Master | | `Kintsugi Master` | | |

Main routes: select the insert, right-click the destination's arrow, choose **Route
to this track only**. Sends: left-click the send insert's arrow and turn the route's
knob down to the level shown. Then save the FL project.

## Things to try

- **Kintsugi Clean Guitars → Warmth and Mellow**: brighter and longer-ringing, or
  rounder.
- **Kintsugi Heavy Guitars → Gain, Tightness and Growl**: from chunky to fully
  crushed.
- **Kintsugi Bass → Tone and Growl**: a rounder or a punchier, growlier bass.
- **Kintsugi Lead → Breath and Scoop**: how airy it is, and how far each note
  slides in.
