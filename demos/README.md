# Demo patches

Thirty-seven patches that show what Gallium can do: seven effects and
thirty instruments. They're built into Gallium: click **Patches** in the toolbar
and pick one. (They're also here as files, to open with **Load**.) Every patch has a row of macros along the top. Turn
them to shape the sound; they're also your DAW's automation parameters.

The **effects** process whatever comes into Gallium (see
[Getting audio in](../docs/manual/USAGE.md#getting-audio-in)). The **instruments**
play from MIDI.

Whole songs made entirely from Gallium in FL Studio are in `Songs`, each with
its patches, MIDI, mixer routing and a preview:
[Afterglow](Songs/Afterglow/README.md) (melodic progressive house),
[Tessellate](Songs/Tessellate/README.md) (prog with jazz harmony, odd meters and
quarter tones) and [Kintsugi](Songs/Kintsugi/README.md) (warm math rock and
Japanese fusion, with a crushing low-tuned break).

## Effects

### Guitar Rig

![Guitar Rig, on the board](images/guitar-rig.png)

A whole guitar rig: plug a guitar into your audio interface and play. The
**Guitar Amp** effect (gate, preamp, tone, power amp and a miked cabinet) with
a compressor and drive pedal in front, and a chorus, echo and reverb after it.

**Play it:** put Gallium on the guitar's track and press **Board**. The
compressor, drive and chorus are switched off until you press their
footswitches: the drive in front of the amp is for solos.

| Macro | Does |
|---|---|
| **Gain** | Clean, through crunch, to high gain |
| **Voice** | The kind of amp: scooped and glassy, to thick and barking |
| **Bass**, **Middle**, **Treble** | The amp's tone controls |
| **Master** | How hard the power amp works: higher is thicker and more squashed |
| **Echo** | How much of the tape delay you hear |
| **Reverb** | How much of the reverb you hear |

*Shows:* the board, effects turned off, an effect built from subgraphs inside a
subgraph, and Shaper nodes at different settings one after another.

### Pitch Correction

![Pitch Correction](images/pitch-correction.png)

Tunes a voice to the song's key. An **Audio to MIDI** hears which note is being
sung and how far off it is, and a subgraph moves the voice that far. It's the same
as the **Pitch Correction** effect, laid out so the key is in view.

**Play it:** put Gallium FX on a track with one dry voice, and choose the song's
key under **Keep notes in**.

| Macro | Does |
|---|---|
| **Amount** | How far it pulls a note into tune |
| **Speed** | How quickly: from a light touch to the hard, robotic effect |

*Shows:* an [Audio to MIDI](../docs/manual/USAGE.md#audio-to-midi) following a
pitch, and a pitch shifter built from two Delays and a pair of ramps.

### Jet Flanger

![Jet Flanger](images/jet-flanger.png)

The classic jet-plane sweep: each side runs through a very short delay with
its own feedback, swept by a slow LFO, then mixed with the dry signal.
The two sides sweep in opposite directions for width.

| Macro | Does |
|---|---|
| **Rate** | How fast it sweeps (0.03 to 1.5 Hz) |
| **Depth** | How far it sweeps (0 to 7 ms) |
| **Manual** | The shortest delay it sweeps from: higher = lower, hollower notches |
| **Feedback** | How intense the notches ring; below the middle it flips to a hollower "negative" flange |
| **Stereo** | From both sides sweeping together (left) to opposite (right) |
| **Mix** | How much flanged sound is mixed in |

*Shows:* an Oscillator as an LFO, Feedback nodes with a moving delay time,
one macro driving several nodes with different ranges.

### Robot Choir Vocoder

![Robot Choir Vocoder](images/robot-choir-vocoder.png)

Sing or talk into Gallium and play chords: the chords speak your words.
Twelve **Vocoder Band** subgraphs each follow your voice in one frequency
band and open the same band of a saw-stack synth by that much.

**Play it:** send your voice to Gallium's input, and play MIDI chords. The
synth is silent until a note is held.

| Macro | Does |
|---|---|
| **Formant** | Shifts the synth's bands down or up: bigger or smaller "mouth" |
| **Sharpness** | Narrow bands (clearer words, more robotic) or wide (smoother) |
| **Smooth** | How quickly the bands follow your voice: crisp to slurred |
| **Air** | Noise mixed into the synth, for clearer S and T sounds |
| **Voice** | Your dry voice mixed back in |
| **Output** | Volume |

*Shows:* one subgraph used twelve times, macros reaching inside subgraphs,
envelope following built from Math and Filter nodes.

### Glass Hall Reverb

![Glass Hall Reverb](images/glass-hall-reverb.png)

A stereo hall reverb built from scratch: four damped **Comb** subgraphs per
side (delays fed back through a lowpass) in parallel, then two **Allpass**
subgraphs in series to smear the echoes into a smooth wash. Left and right
use slightly different delay times, so the tail is wide.

| Macro | Does |
|---|---|
| **Size** | The room's size: all eight comb delays together |
| **Decay** | How long the tail lasts |
| **Damping** | How quickly the tail loses its highs: bright glass to dark stone |
| **Pre-delay** | A gap before the reverb starts (0 to 150 ms), for clarity |
| **Diffusion** | How smooth (high) or grainy and echoey (low) the tail is |
| **Mix** | Dry to wet |

*Shows:* feedback loops through Delay nodes, two reusable subgraphs.

### Tape Ping-Pong

![Tape Ping-Pong](images/tape-ping-pong.png)

A tempo-synced echo that bounces left, right, left, with tape character:
every repeat gets darker, thinner, slightly wobbly and saturated, so at high
Feedback it builds into a warm, self-limiting swirl instead of exploding.

| Macro | Does |
|---|---|
| **Time** | The echo time, snapped to the tempo (straight and dotted notes) |
| **Feedback** | How many repeats: one, a few, or near-endless |
| **Tone** | How dark each repeat gets |
| **Wobble** | Tape wow: a slow pitch wobble on the repeats |
| **Drive** | Tape saturation on the repeats |
| **Mix** | How loud the echoes are |

*Shows:* a tempo-synced Delay, a cross-feedback loop, saturation built from
Math nodes.

### Bit Mangler

![Bit Mangler](images/bit-mangler.png)

Destruction, in stages: a **Wavefolder** subgraph folds loud peaks back on
themselves, a bitcrusher steps the signal down to a few levels, and a ring
modulator adds clangy metallic tones.

| Macro | Does |
|---|---|
| **Fold** | How hard it drives into the wavefolder |
| **Bits** | Crushing: from subtle grit to a few harsh steps |
| **Ring** | Ring modulation, mix and pitch together: from none to clangy |
| **Tone** | A lowpass after it all, to tame the fizz |
| **Mix** | Dry to wet |
| **Output** | Volume |

*Shows:* waveshaping and quantising with Math nodes (modulo, power), a
subgraph that's also used by Tearing Growl.

## Instruments

### Hyper Supersaw

![Hyper Supersaw](images/hyper-supersaw.png)

The trance and EDM lead/chord sound: seven detuned saws per note, spread
across the stereo field, with a square sub, through a stereo lowpass with
its own envelope and a short stereo echo.

| Macro | Does |
|---|---|
| **Detune** | From a single clean saw (left) to a huge, shimmering spread |
| **Cutoff** | Filter brightness |
| **Filter Env** | How much each note's start opens the filter: a "pluck" on top |
| **Resonance** | Filter peak |
| **Attack** | From an instant start to a slow swell |
| **Release** | How long notes ring after you let go |
| **Space** | The stereo echo |

*Shows:* the Envelope in each Oscillator's **Volume** socket (every note gets
its own), Poly oscillators, one macro moving six oscillators' detune in
opposite directions.

### Aurora Pad

![Aurora Pad](images/aurora-pad.png)

A slow, breathing pad. Each note, inside a **voice box**, layers two glassy
custom waveforms (one an octave up), a soft saw and a sine sub, through its
own filter that swells open with its own envelope. A slow LFO breathes the
brightness of them all; a stereo chorus and a dark echo widen it.

| Macro | Does |
|---|---|
| **Brightness** | Overall filter brightness |
| **Motion** | How much (and how fast) the brightness breathes |
| **Swell** | How slowly each note swells in |
| **Release** | How long notes fade after you let go |
| **Chorus** | Chorus depth: from still to lush and wide |
| **Space** | The echo's level and length |

*Shows:* a voice box (a per-note filter and envelope), custom waveforms, a
chorus built from LFO-swept Delay nodes.

### Tearing Growl

![Tearing Growl](images/tearing-growl.png)

A bass that talks: saw and square folded through the **Wavefolder**, then
two "vowel" bandpass filters swept by an LFO that's locked to the tempo,
over a clean sine sub. It plays one note at a time (a one-voice voice box),
and the wobble restarts with every new note.

**Play it:** low notes, held. To change the wobble's speed, set the rate on
the LFO Oscillator (it's tempo-synced: 1/4, 1/8, 1/16, triplets...).

| Macro | Does |
|---|---|
| **Growl** | How far the vowels sweep: from a steady tone to a full "yoy-yoy" |
| **Snarl** | How sharp and vocal the vowel filters are |
| **Formant** | Shifts the vowels down (darker, bigger) or up (nasal) |
| **Drive** | How hard it hits the wavefolder: from round to tearing |
| **Cutoff** | A lowpass on the top end |
| **Sub** | The clean sine sub underneath |

*Shows:* a tempo-synced LFO, formant filtering, a one-voice voice box, a
subgraph shared with Bit Mangler.

### FM Growl

![FM Growl](images/fm-growl.png)

One sine pushing another through its **Phase (FM)** socket. How hard it pushes
follows an Envelope, so every note opens up into a growl and closes again, and an
LFO locked to the tempo keeps long ones moving. A Shaper gives it teeth. Then it
goes through a **Throat** for each side: three filters that make the vowels, heavy
drive, and a squash in three bands that brings everything up to the front. A
clean sine holds the bottom.

**Play it:** low notes, one at a time. How hard you hit a key picks the vowel. For
another rhythm, change the **Rate** of the Oscillator set to BPM.

| Macro | Does |
|---|---|
| **Growl** | How hard it's pushed: from a hum to a roar |
| **Throat** | How far the vowels open |
| **Bite** | How hard the throats are driven |
| **Sub** | The clean sine underneath |

*Shows:* [FM](../docs/manual/USAGE.md#fm) moved by an Envelope and a tempo-synced
LFO, formant filtering, squashing in bands.

### Resampled Growl

![Resampled Growl](images/resampled-growl.png)

The way heavy bass is often made, in one patch: make a sound, record it, mangle
the recording, and record that. An FM growl is recorded at F1 and played an octave
lower, which makes it slower and deeper. It goes through a comb filter, another
mouth and a squash, a little different on each side, and the result is recorded
again. That second recording is what you play, with a clean sine under it.

**Play it:** low notes. How hard you hit a key picks the vowel. Then turn anything
on a faded node: both recordings are made again a moment later.

| Macro | Does |
|---|---|
| **Mouth** | How much of the vowel you hear |
| **Bite** | How hard it's driven at the end |
| **Sub** | The clean sine underneath |

*Shows:* [resampling](../docs/manual/USAGE.md#resampling), twice over. Everything
before the second recording is free: it takes about a third of the processor that
FM Growl does.

### Drum Kit

![Drum Kit](images/drum-kit.png)

A full drum kit to play from MIDI: 34 drums on the General MIDI drum map,
the notes every drum pad, drum machine and drum track already uses, so a
drum part plays straight away. Nothing is sampled. Each drum is synthesised
from one of five little engines: a **membrane** (a sine that drops in pitch,
plus a click: kicks, toms, bongos, congas), a **snare** (a pitched body plus
noise), a **clap** (three quick bursts and a tail), **metal** (six detuned
square waves, the way an 808 makes its hats and cymbals, plus noise) and a
**bell** (squares through a resonant filter: cowbell, agogos, claves, wood
blocks).

Every drum is a Subgraph node named for it, beside a MIDI In listening to
just its note, and plays louder the harder you hit. Its own knobs (Pitch,
Decay, Tone, Level, Pan...) tune it; Open it to change how it's made. Each
plays once per note, with two voices, so a quick second hit doesn't cut the
first off, and a drum that isn't sounding costs nothing. A Mixer at the top
of each column adds up its drums.

**Play it:** any MIDI channel; MIDI drum notes:

| Note | Key | Drum | Note | Key | Drum |
|---|---|---|---|---|---|
| 35 | B0 | Kick 2 | 52 | E2 | China |
| 36 | C1 | Kick | 53 | F2 | Ride Bell |
| 37 | C#1 | Side Stick | 54 | F#2 | Tambourine |
| 38 | D1 | Snare | 55 | G2 | Splash |
| 39 | D#1 | Clap | 56 | G#2 | Cowbell |
| 40 | E1 | Snare 2 | 57 | A2 | Crash 2 |
| 41 | F1 | Low Floor Tom | 59 | B2 | Ride 2 |
| 42 | F#1 | Closed Hat | 60 | C3 | High Bongo |
| 43 | G1 | High Floor Tom | 61 | C#3 | Low Bongo |
| 44 | G#1 | Pedal Hat | 62 | D3 | Mute High Conga |
| 45 | A1 | Low Tom | 63 | D#3 | Open High Conga |
| 46 | A#1 | Open Hat | 64 | E3 | Low Conga |
| 47 | B1 | Low-Mid Tom | 67 | G3 | High Agogo |
| 48 | C2 | Hi-Mid Tom | 68 | G#3 | Low Agogo |
| 49 | C#2 | Crash | 75 | D#4 | Claves |
| 50 | D2 | High Tom | 76 | E4 | High Wood Block |
| 51 | D#2 | Ride | 77 | F4 | Low Wood Block |

| Macro | Does |
|---|---|
| **Kick** | Both kicks shorter and tighter (left) or longer and boomier (right) |
| **Snare** | The snares' rattle: how loud and how long |
| **Toms** | Tunes all six toms down or up together |
| **Hats** | How long the hats ring |
| **Cymbals** | How long the crashes, rides, china and splash ring |
| **Brightness** | Every hat and cymbal darker or brighter |
| **Drive** | Saturation on the whole kit |
| **Volume** | Volume |

*Shows:* MIDI Ins listening to one key each, Subgraphs that play once per
note, one design reused as many differently tuned drums, Envelopes that
always ring out however short the note.

### Circuit Drums

![Circuit Drums](images/circuit-drums.png)

A drum machine that plays itself, in time with your DAW: kick on every beat,
snare on 2 and 4, closed hats on the off-beats, an open hat at the end of
each bar. Every sound is synthesised: a sine with a pitch drop for the
kick, filtered noise and a tone for the snare, highpassed noise for the hats.

The **pattern** is made of nothing but tempo-synced square waves, added
(OR) and multiplied (AND) together.

**Play it:** it starts on its own. You can also play the drums from MIDI:
C1 kick, D1 snare, F#1 closed hat, A#1 open hat.

| Macro | Does |
|---|---|
| **Pattern** | The built-in pattern on (right) or off (left, play them yourself) |
| **Kick Punch** | How far the kick's pitch drops: from a soft thud to a hard punch |
| **Kick Decay** | From a tight click to a long 808-style boom |
| **Snare Snap** | The snare's length and brightness |
| **Hat Decay** | How long the hats ring |
| **16ths** | Adds hats on the in-between 16ths |
| **Drive** | Saturation on the whole kit |

*Shows:* logic built from audio-rate Math, tempo-synced oscillators,
Envelopes triggered by Gate signals and by MIDI at once, MIDI Ins listening
to one key each.

### Gallium Bloom

![Gallium Bloom](images/gallium-bloom.png)

Gallium's signature: hold any key and twenty voices begin as a soft, glassy
shimmer, each drifting on its own. Slowly they gather, then sweep apart and
down, the lowest falling through octaves, until they land on a huge,
detuned E♭ add 9 chord over a deep E♭ floor, swelling as they arrive. Let
go and the chord fades into its reverb, holding its notes to the end.

Each voice is a copy of the **Swarm Voice** subgraph: it wanders around its
starting pitch on two slow LFOs of its own and glides (evenly, in pitch) to
its note of the chord as the patch's glide envelope rises.

**Play it:** hold any key for at least 15 seconds, or turn **Play** up (and
back down to let it fade).

| Macro | Does |
|---|---|
| **Play** | Starts it without a keyboard (turn it down to let it fade) |
| **Gather** | How long the voices take to arrive: 4 to 20 seconds |
| **Drift** | How far each voice wanders while it waits |
| **Brightness** | How bright the chord opens up |
| **Depth** | The deep E♭ underneath |
| **Space** | The reverb's level and length |
| **Fade** | How long it fades after you let go |

*Shows:* one subgraph used twenty times with different settings, envelopes
used as a timeline (their curves shape the gathering and the fade), even
pitch glides built from Math (power), a reverb from the Glass Hall's
subgraphs.

### Nylon Pluck

![Nylon Pluck](images/nylon-pluck.png)

A plucked string, modelled rather than sampled (Karplus–Strong): each note
is a short burst of noise ringing around a Feedback delay exactly one period
of the note long, which makes it sing at that pitch. Played harder (higher
velocity), it plucks harder.

| Macro | Does |
|---|---|
| **Brightness** | How bright the pluck is: from a thumb to a pick |
| **Pick Position** | Where on the string it's plucked: near the bridge (thin) to the middle (round) |
| **Sustain** | How long the string rings |
| **Body** | A resonant wooden body under the string |
| **Release** | How quickly the string is damped when you let go |
| **Space** | A little stereo echo |

*Shows:* physical modelling with a Feedback node, the MIDI In's **Pitch** and
**Velocity** inside a voice box (each note its own), a comb filter for pick
position.

### Tine Keys

![Tine Keys](images/tine-keys.png)

An electric piano made with FM: per note, a sine wave bends the pitch of
another sine at the same pitch. The bending fades fast, so each note starts
with a bright bark and settles to a round, bell-like tone, and the harder
you play, the more it barks. A short ping two octaves up is the tine; then
the classic auto-pan, a little chorus and a room.

| Macro | Does |
|---|---|
| **Bark** | How much harder playing brightens the attack |
| **Tine** | The ping on top of each note |
| **Decay** | How long a held note rings (1.5 to 9 s) |
| **Tremolo** | How far the sound pans side to side |
| **Chorus** | A gentle chorus |
| **Space** | The room |

*Shows:* FM built from two Oscillators and Math (the MIDI In's **Pitch** and
**Velocity** per note, inside a voice box), envelopes shaping tone as well
as volume, the built-in Tremolo, Chorus and Reverb as subgraphs.

### Velvet Strings

![Velvet Strings](images/velvet-strings.png)

A string machine in the spirit of the 70s ensembles: per note, two saws
tuned a few cents apart (one on each side) and one an octave down for body,
swelling in and fading out on their own. A deep ensemble chorus and a hall
make a section of it; vibrato breathes underneath, and the mod wheel adds
more.

| Macro | Does |
|---|---|
| **Swell** | How slowly the notes fade in |
| **Release** | How long they fade out after you let go |
| **Brightness** | How bright the section is |
| **Ensemble** | The chorus that turns a few saws into many players |
| **Vibrato** | The vibrato always there (the mod wheel adds up to 18 cents more) |
| **Space** | The hall |

*Shows:* an Envelope wired straight into Oscillators' **Volume** (each note
its own), one vibrato LFO added to fixed detunes with Math, the **Mod
Wheel** output, the built-in Chorus and Reverb.

### Cathedral Choir

![Cathedral Choir](images/cathedral-choir.png)

Voices singing "ah", made from scratch the way a voice is: saws for the
vocal cords, a breath of noise, and three resonant band-pass filters at the
formants of the vowel, as the throat and mouth would shape them. The
**Vowel** knob moves all three, from "ah" through "oh" to "oo".

| Macro | Does |
|---|---|
| **Vowel** | From "ah" (left) to "oo" (right) |
| **Breath** | The air in the voices |
| **Swell** | How slowly the choir comes in |
| **Vibrato** | How much the voices waver |
| **Ensemble** | The chorus that makes a few voices a choir |
| **Space** | The cathedral |

*Shows:* formant synthesis with parallel band-pass Filters, one macro moving
three filters along different ranges, a shared Envelope (with **Restart on
each note** off) for the breath, noise from a Random node.

### Singer

![Singer](images/singer.png)

A voice that sings real words. Each of the forty lowest keys, C-2 to D#1, is a
sound: a vowel, or a consonant like S, M or T. They choose it and make none
themselves, and the last one you press counts. Every key from E1 up sings that
sound, one note or a whole chord.

Nothing in it is recorded. It's made the way a voice is: a pair of vocal folds
for every note, all going through one throat and mouth, which the low keys move.

**Play it:** the comments beside the nodes say which key is which. To sing "sun",
hold a note and press **S**, **UH** and **N** under it (C1, F-2, E-1). Longer
lines are easiest in your DAW's piano roll, with the words along the bottom and
the tune above them. FL Studio names keys two octaves higher than Gallium does,
so there the words are C0 to D#3.

| Macro | Does |
|---|---|
| **Size** | The size of the singer, from a child (left) to a giant (right) |
| **Vibrato** | How much the voice wavers on long notes |
| **Breath** | The air in the voice |
| **Space** | The room it's in |

The mod wheel strains the voice.

*Shows:* two MIDI In nodes splitting the keyboard, drawn waveforms used as lists
of numbers that a key looks up, formant synthesis with five Filters in a row, and
a Subgraph that plays **Once per note** feeding one that doesn't.

### Crystal Bells

![Crystal Bells](images/crystal-bells.png)

Bells from FM: per note, a modulator at 3.5 times the note's pitch, not a
whole number, gives the clangorous, inharmonic partials of struck metal.
The modulation dies away more slowly than the strike, so each bell strikes
bright and then rings pure. A second partial at 2.76 times the pitch, a few
cents apart on each side, shimmers across the stereo field.

| Macro | Does |
|---|---|
| **Hardness** | How hard the mallet is, and how much harder playing hits |
| **Metal** | The modulator's ratio: from glassy (left) to gong-like (right) |
| **Ring** | How long the bells ring, held and after you let go |
| **Shimmer** | The beating partial on top |
| **Echo** | A tempo-synced echo |
| **Space** | The hall |

*Shows:* FM with an inharmonic ratio, two outputs from one voice box (left
and right), the built-in Tape Delay and Reverb.

### Neon Pluck

![Neon Pluck](images/neon-pluck.png)

The future-bass chord pluck: per note, three saws spread apart, through a
low-pass filter whose envelope snaps shut, so each chord stab sparkles and
then tucks away. Left and right each have their own filter. A ping-pong
echo in time with the song and a short hall fill the gaps.

| Macro | Does |
|---|---|
| **Pluck** | How long the filter stays open: a click to a soft "pew" |
| **Brightness** | Where the filter rests |
| **Spread** | How far apart the saws are tuned |
| **Length** | How long the notes ring |
| **Echo** | The ping-pong echo |
| **Space** | The hall |

*Shows:* a per-note filter envelope (a voice box), velocity opening the
filter, one macro moving two detunes in opposite directions.

### Ladder Bass

![Ladder Bass](images/ladder-bass.png)

A classic analog bass, one note at a time: two saws a few cents apart and a
square an octave down, through a 24 dB low-pass whose envelope snaps shut on
every note, harder the harder you play. A touch of drive makes it speak on
small speakers.

| Macro | Does |
|---|---|
| **Cutoff** | Where the filter rests |
| **Punch** | How far the envelope opens it |
| **Decay** | How quickly it closes again |
| **Resonance** | The squelch |
| **Drive** | How hard it's driven |
| **Sub** | The square an octave down |

*Shows:* the filter envelope pattern (cutoff × (1 + envelope × amount)) with
velocity in the amount, a Range for a knob that sweeps like a frequency,
the built-in Drive.

### Boom 808

![Boom 808](images/boom-808.png)

The trap and hip-hop 808: a sine, one note at a time, that starts high and
drops to the note in a few tens of milliseconds (the punch), then rings for
as long as **Length** says. A click on top and some drive bring it through
on a phone.

| Macro | Does |
|---|---|
| **Punch** | How far above the note it starts (up to two and a half octaves) |
| **Length** | How long it rings |
| **Drive** | How hard it's driven |
| **Tone** | How bright the drive is |
| **Click** | The click at the start |
| **Dirt** | How much of the driven sound is mixed in |

*Shows:* an Envelope into an Oscillator's **Detune** for a pitch drop, noise
through an Envelope for a click, the built-in Drive.

### One Key Song

Hold one key and a whole track plays in its minor key: pads and an arpeggio, then kick, hats, claps and bass at bar 5, a build with a rising sweep at bar 13, and the drop with a lead melody at bar 17, which carries on while you hold. Let go and it fades out. It follows your DAW's tempo; at 120 BPM the sections change on the bar.

Macros: **Drums**, **Bass**, **Pads**, **Arp**, **Lead**, **Pump**, **Echo**, **Space**.

*Shows:* every rhythm and note sequence drawn as a custom waveform on a tempo-synced Oscillator, Envelopes chained as timers for the arrangement, a whole song in a one-voice box.

### Concert Grand

A grand piano from real recordings, soft and hard strikes both. Play harder and it gets louder and brighter, as the real one does; bass notes take longer to stop when you let go, and the highest ones ring on.

Macros: **Dynamics**, **Brightness**, **Release**, **Width**, **Hall**, **Hall Size**.

*Shows:* a whole piano voice in one Subgraph that plays **Once per note**. Open **Piano** to see how: Math nodes find the nearest of the 22 recorded notes and set the Samplers' **Start**, **End** and **Speed**, and velocity fades between two samples. The recordings are in the public domain, so what you make with them is yours, with nobody to credit.

### Suitcase Keys

A tine electric piano modelled on the real thing: a sine-like tine through a pickup that isn't linear, so harder playing adds the bark. Low notes ring longer. Then the amp's stereo vibrato, a little grit and a room.

Macros: **Bark**, **Tine**, **Decay**, **Vibrato**, **Speed**, **Grit**, **Space**.

*Shows:* a waveshaper built from Math (x + bark x² + x³), key-tracked decay with Math power, the built-in Tremolo.

### 80s FM Piano

The glassy FM electric piano of 80s ballads: a sine frequency-modulated by the note (the body), a second one a few cents sharp, and a ring-modulated partial at 14 times the pitch for the metallic "ding", all answering to velocity, then chorus and hall.

Macros: **Tine**, **Body**, **Decay**, **Chorus**, **Width**, **Space**.

*Shows:* FM and ring modulation from Oscillators and Math in a voice box.

### Tonewheel Organ

A drawbar organ: nine sine tonewheels per note in five drawbar groups, single-trigger percussion, key click, tube drive when you want it (the **Drive** knob starts at 0), and a rotating speaker whose horn and drum speed up and slow down gradually. **Rotary** or the mod wheel switches slow and fast.

Macros: **Bass**, **Body**, **Octaves**, **Fifth**, **Top**, **Percussion**, **Drive**, **Rotary**.

*Shows:* a rotating speaker from Delays (pitch wobble), Math (level), a crossover, and Feedback nodes as a slow lag on the rotor speed.

### Tape Flute

The tape-replay keyboard's flute, from real flute recordings (the built-in **Tape Flute** sample): eight seconds per note like the tape strips, a soft start, shared wow and flutter, a little hiss, and the machine's narrow, warm tone.

Macros: **Wobble**, **Tone**, **Attack**, **Release**, **Hiss**, **Space**.

*Shows:* a built-in sample, Start and End picking a note, a shared Speed wobble for every voice.

### Synth Brass

Big 80s polysynth brass: two saws per note through a low-pass that swells open and settles back, harder the harder you play, a scoop into each note, and vibrato on the mod wheel.

Macros: **Brightness**, **Bite**, **Swell**, **Release**, **Ensemble**, **Space**.

*Shows:* a filter envelope with velocity, a pitch envelope into Detune.

### Kalimba

A thumb piano from its physics: a ringing tine with two brief inharmonic overtones, a soft thump in a wooden box resonance, then a dotted echo and a room.

Macros: **Tink**, **Ring**, **Thump**, **Echo**, **Space**.

*Shows:* modal synthesis with sines at inharmonic ratios, key-tracked decay.

### Acid Line

The squelchy acid bass line: a saw (or square) through a resonant low-pass that snaps shut, accents on hard-played notes, and slides only between notes you play legato. Then drive, a compressor and a dotted echo.

Macros: **Cutoff**, **Resonance**, **Env Mod**, **Decay**, **Accent**, **Glide**, **Wave**, **Drive**.

*Shows:* slide as a low-pass filter on the Pitch value whose speed changes when a key is already held (a Delay on Gate), envelopes that a legato note doesn't restart.

### Meltdown

An analog bass that overheats. Cold, it's a tight three-oscillator bass. Hold a note and it heats up over a few seconds: the oscillators drift apart, the mixer overloads, the filter opens and starts to ring, and the sub oscillator shakes it into a growl. **Temperature** sets how far it goes, **Heat Time** how quickly.

Macros: **Temperature**, **Heat Time**, **Cutoff**, **Ring**, **Punch**, **Sub**, **Echo**, **Space**.

*Shows:* one Envelope driving pitch drift, overload, filter and growl at once; a filter modulated at audio rate.

### Dark Matter

A slow, dark mass for drones and scenes. Six voices per note start scattered, fall into place, and then never quite hold still, through an overloaded filter that rises and sinks on its own. **Gravity** pulls the voices together; turn it down and they wander into a cluster.

Macros: **Gravity**, **Unrest**, **Depth**, **Rumble**, **Scrape**, **Swell**, **Echo**, **Void**.

*Shows:* a subgraph that plays once per note, Oscillators set to the note through their MIDI sockets, slow Random nodes as drift.

### Chainsaw

Heavy, distorted riffs. Two takes of the same part, detuned differently, each through its own amp, left and right, with the low end clean in the middle. How hard you play is the picking hand: soft notes are short palm mutes, hard ones ring out. **Rust** makes it rougher.

Macros: **Gain**, **Tight**, **Tone**, **Thump**, **Mute**, **Pick**, **Rust**, **Room**.

*Shows:* a guitar amp built as a subgraph (tighten, two overloaded stages, a cabinet), velocity into an Envelope's Decay and Sustain.

### Steelworks

Hold one key and an industrial machine starts up: a press, a chain on the note you hold, a hammer, struck metal and steam, all through one distorted amp. The two-bar pattern follows your DAW's tempo.

Macros: **Press**, **Chain**, **Hammer**, **Metal**, **Steam**, **Cutoff**, **Gain**, **Room**.

*Shows:* rhythms drawn as custom waveforms on tempo-synced Oscillators, Envelopes started from their Gate.
