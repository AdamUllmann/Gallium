# Built-in samples

These samples are compiled into Gallium, for the Sampler's built-in
samples (Load… → Built-in) and the demo patches that use them. The piano
and the flute hold several notes one after another; the patch picks one
per key with the Sampler's Start and End.

## Grand Piano.ogg

15 notes (A0 to A7, every 6 semitones, velocity layer 12 of 16) from the
**Salamander Grand Piano V3** by Alexander Holm, a Yamaha C5 recorded at
48 kHz. Licensed under the Creative Commons Attribution 3.0 Unported
licence (CC BY 3.0, https://creativecommons.org/licenses/by/3.0/).

Changes: each note trimmed to start at its attack, cut to
14 s × 0.9^k (k = 0 for A0 up to 14 for A7) and faded out over its last
third, raised by 5 dB, joined into one file and encoded as Ogg Vorbis.

Source: https://archive.org/details/SalamanderGrandPianoV3 (via
https://github.com/sfzinstruments/SalamanderGrandPiano).

## Tape Flute.ogg

10 flute notes (C4 to C7, every 4 semitones) from **VS Chamber
Orchestra: Community Edition** (VSCO 2 CE) by Versilian Studios, recorded
by Sam Gossner and Simon Dalzell. Released into the public domain under
CC0 1.0 (https://creativecommons.org/publicdomain/zero/1.0/).

Changes: mixed to mono, tuned to the exact pitch, the G♯ notes made by
taking the A a semitone down, levelled to the same sustained loudness,
cut to 8 seconds each, joined into one file and encoded as Ogg Vorbis.

Source: https://github.com/sgossner/VSCO-2-CE

## Drum Loop.ogg and Keys Loop.ogg

Two bars each at 120 BPM (exactly 4 seconds, mono), made to loop without a
seam and to play together. Made with Gallium itself, for Gallium: the drums
with the Circuit Drums demo, the keys with Suitcase Keys.
