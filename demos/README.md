# Demo patches

Eleven patches that show what Gallium can do: five effects and six
instruments. They're built into Gallium: click **Patches** in the toolbar
and pick one. (They're also here as files, to open with **Load**.) Every patch has a row of macros along the top. Turn
them to shape the sound; they're also your DAW's automation parameters.

The **effects** process whatever comes into Gallium (see
[Getting audio in](../docs/USAGE.md#getting-audio-in)). The **instruments**
play from MIDI.

## Effects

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
