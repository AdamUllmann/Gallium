# Afterglow — a whole song made with Gallium

**Afterglow** is a melodic progressive house track: 124 BPM, F minor, 80 bars (2:35).
Every sound in it comes from **12 Gallium instances** running together in FL Studio:
7 instruments and 5 effects, including the master chain. There are no samples and
no other plugins. Hear it first: [Afterglow (preview).mp3](Afterglow%20(preview).mp3).

| | Instance | Patch | What it is |
|---|---|---|---|
| Instrument | Kick | `Afterglow Kick` | A sine diving from about 280 Hz to 47 Hz, a click, soft-clipped |
| Instrument | Drums | `Afterglow Drums` | Gallium's Drum Kit, darker and quieter for the song |
| Instrument | Bass | `Afterglow Bass` | Rolling offbeat bass: two saws through a plucked 24 dB filter, a clean sine sub underneath |
| Instrument | Pad | `Afterglow Pad` | Four detuned saws per note, split left and right, with a filter that sweeps every two bars |
| Instrument | Lead | `Afterglow Lead` | A seven-saw supersaw; harder notes open the filter |
| Instrument | Pluck | `Afterglow Pluck` | The 16th-note arpeggio: saws and a square, with a snappy filter |
| Instrument | Riser FX | `Afterglow Riser FX` | Middle C (note 60) plays a 4-bar noise sweep with a rising tone; the C below it (note 48) plays a downbeat impact |
| Effect | Drum Bus | `Afterglow Drum Bus` | Glue compressor, saturation and a gentle top cut |
| Effect | Music Bus | `Afterglow Pump` | Sidechain-style ducking on every beat, locked to FL's tempo |
| Effect | Reverb | `Afterglow Reverb Send` | A large hall, fully wet, with the lows cut |
| Effect | Delay | `Afterglow Delay Send` | Dotted-eighth ping-pong tape echo, fully wet |
| Effect | Master | `Afterglow Master` | Low cut, a little air, glue compression and a soft limiter |

The balance is built into the patches, so **every mixer fader stays at its default
of 0 dB**. Each patch has a **Volume** macro (middle = the mixed level), plus macros
for its main sound controls.

## 1. Build both Gallium plugins

FL needs two plugins: **Gallium**, the instrument, and **Gallium FX**, the effect
used in the mixer. `scripts\build.bat` builds the instrument. Build the effect into
its own folder so the two builds don't overwrite each other's settings:

```
cmake -B build-fx -A x64 -DGALLIUM_BUILD_AS_INSTRUMENT=OFF
cmake --build build-fx --config Release --parallel
```

Then copy both `.vst3` folders into `C:\Program Files\Common Files\VST3`:

- `build\Gallium_artefacts\Release\VST3\Gallium.vst3`
- `build-fx\Gallium_artefacts\Release\VST3\Gallium FX.vst3`

Copying there needs an administrator window. Alternatively, add both `VST3` folders
as search paths in FL's plugin manager. In FL, open **Options → Manage plugins → Find
plugins**. Gallium should appear under Generators and Gallium FX under Effects.

## 2. Make the patches easy to pick

Copy everything in `Patches` into `Documents\Gallium\Patches`. The patches then
appear under **Your patches** in every Gallium's **Patches** browser. You can also
use **Load** and open them from this folder instead.

## 3. Set up FL Studio

1. Start a new project and set the **tempo to 124**. Set it before loading the
   patches; Pump, Pad and Delay lock to it.
2. **Channel rack**: add **Gallium** 7 times. Rename the channels Kick, Drums, Bass,
   Pad, Lead, Pluck and Riser FX. In each one, open the Patches browser and load its
   `Afterglow …` patch.
3. **Notes**: work in Pattern 1. For each channel, open its piano roll and use the
   piano roll's menu: **File → Import MIDI file**. Pick the matching file from
   `MIDI`, for example `3 Bass.mid` for Bass. Each file is the whole 80-bar part.
   (Dragging a `.mid` file from FL's browser onto a channel does the same.)
4. **Playlist**: put Pattern 1 at bar 1. It runs the whole song.
5. Point each channel at its mixer insert. In the channel's settings, set the
   **Track** number, or select the channel and press Ctrl+L on an empty insert:

| Insert | Name | Gallium FX patch on it | Goes to | Sends (send level) |
|---|---|---|---|---|
| 1 | Kick | — | 8 Drum Bus | |
| 2 | Drums | — | 8 Drum Bus | |
| 3 | Bass | — | 9 Music Bus | |
| 4 | Pad | — | 9 Music Bus | 10 Reverb (−8 dB) |
| 5 | Lead | — | 9 Music Bus | 10 Reverb (−10 dB), 11 Delay (−12 dB) |
| 6 | Pluck | — | 9 Music Bus | 10 Reverb (−12 dB), 11 Delay (−10 dB) |
| 7 | Riser FX | — | Master | 10 Reverb (−8 dB) |
| 8 | Drum Bus | `Afterglow Drum Bus` | Master | |
| 9 | Music Bus | `Afterglow Pump` | Master | |
| 10 | Reverb | `Afterglow Reverb Send` | 9 Music Bus | |
| 11 | Delay | `Afterglow Delay Send` | 9 Music Bus | |
| Master | | `Afterglow Master` | | |

To put Gallium FX on an insert, select the insert, click an empty slot in its effect
list, choose **Gallium FX**, and load the patch from its Patches browser.

### Routing in FL's mixer

- **Main route.** Select the source insert, for example 1 Kick. Right-click the small
  arrow at the bottom of the destination, for example 8 Drum Bus, and choose
  **Route to this track only**. This replaces the default route to Master.
- **Sends.** Select the source insert and left-click the arrow at the bottom of the
  send insert, for example 10 Reverb. This adds a route without removing the main
  one. Turn the new route's knob down to the send level in the table; FL's hint bar
  shows the dB value as you turn it.
- **Reverb and Delay feed the Music Bus, not Master.** That way the reverb and echoes
  pump along with the music. Bass is on the Music Bus too, so it ducks under every
  kick like a real sidechain.

Leave the faders where they are. Keep the master fader at 0 dB too: Afterglow Master
already sets the final loudness, about −9 LUFS in the drops, peaking at −0.8 dBFS.

## 4. Play

Press play. If it crackles, raise the buffer size in **Options → Audio settings**.
Twelve Gallium instances are a real load.

Then save it as an FL Studio project (**File → Save as**). The project keeps each
Gallium's whole patch inside it, so it opens exactly as you left it, even if you
change the patch files later.

## The arrangement

| Bars | Section |
|---|---|
| 1–16 | Intro: kick, hats and the Pluck. Claps, Pad and Bass join at bar 9 |
| 17–32 | Breakdown: the chords open up and the hook plays softly. A snare roll and riser build from bar 25 |
| 33–48 | Drop: everything, the hook played hard |
| 49–56 | Breather, then a second build |
| 57–72 | Second drop, the hook brighter still |
| 73–80 | Outro |

The chords are Fm, D♭maj7, A♭ and E♭ — a bar each, all the way through.

## Things to try

- **Afterglow Pump → Depth**: how hard the music ducks under the kick. Release sets
  how fast it comes back.
- **Afterglow Lead → Detune and Brightness**: from a single saw to a wall of them.
- **Afterglow Master → Loudness**: louder or softer masters, with the limiter
  catching the peaks.
- **Afterglow Bass → Pluck, Grit and Sub**: the bass's character.
- **Automate the macros**: Gallium's macros are plugin parameters, so FL can automate
  them. Try a filter sweep on the Pad's Brightness through the breakdown.
