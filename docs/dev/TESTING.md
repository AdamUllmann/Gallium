# Testing

Gallium has two developer tools: `gallium-render`, which plays a patch offline
into a WAV file, and the tests built on it, which notice when a change to the
code changes how the demo patches sound, makes the sound depend on the DAW's
buffer size, breaks saving and reopening a project, reports too short a tail
to the host, makes the audio thread allocate or lock, or makes a patch more
expensive to run. CI also runs [pluginval](https://github.com/Tracktion/pluginval)
on the built plugin.

Both are developer tools, not part of the plugin. Their options, the
fingerprint format and the test cases can change whenever that helps; nothing
outside this repository depends on them.

## Running the tests

```sh
# macOS / Linux
./scripts/test.sh

# Windows (needs Python 3)
scripts\test.bat
```

This builds `gallium-render` into `build/testing/`, a build of its own (your
normal build in `build/` isn't changed), then:

1. checks that every patch in `demos/` loads;
2. renders each test case and compares it with its reference;
3. renders each case at block sizes 32, 100 and 1024 and checks it sounds
   the same as at 512 (`--block-sweep`, below);
4. saves and reopens each case and checks nothing changed (`--roundtrip`,
   below);
5. checks the tail each case reports to the host is long enough (`--tail`);
6. on Linux, checks the audio thread never allocates, frees or locks
   (`--rt`);
7. runs `gallium-render`'s own checks of single parts, from packs to Unison. Each
   has a section below, and `tests/CMakeLists.txt` lists them all.

The first run takes a few minutes; after that, a run takes about a minute
or two plus whatever needs recompiling. Passing any arguments runs only 2,
with those arguments -- e.g. `./scripts/test.sh --cpu` for the CPU check,
which isn't in the default run (it takes a minute or two and needs
valgrind).

```
Rendering 12 cases with .../gallium-render
  ok       gallium-bloom          loudness +0.00 dB, 0/172 frames over tolerance  (0.8 s)
  FAIL     nylon-pluck            loudness +0.20 dB, 90/102 frames over tolerance  (0.1 s)
             - 90 of 102 sounding frames differ (allowed 2%); worst: 157 off by 2.0 dB at 2.50 s
```

Arguments go to `tests/audio/run.py`:

| | |
|---|---|
| `--case NAME` | only cases matching NAME (wildcards allowed, repeatable) |
| `--keep-audio DIR` | also write each case's WAV to DIR, to listen to |
| `--update` | store this render as the new reference |
| `--block N` | render in blocks of N samples instead of 512 |
| `--block-sweep` | only check each case sounds the same at several block sizes |
| `--roundtrip` | only check saving and reopening each case changes nothing |
| `--tail` | only check the tail reported to hosts covers each case's decay |
| `--rt` | only check the audio thread never allocates, frees or locks (Linux) |
| `--cpu` | only compare each case's instruction count with the baseline (valgrind); `--update` stores it |
| `--list` | list the cases |

The tests are also registered with CTest, for a build configured with
`-DGALLIUM_BUILD_TOOLS=ON`: `ctest --test-dir build/testing -C Release`.

## When a test fails

A failing case means the patch now sounds different. That's either a bug, or
the point of your change.

1. Listen: `./scripts/test.sh --case nylon-pluck --keep-audio /tmp/audio`, and
   compare with a render from before your change (`git stash`, run again into
   another folder).
2. If the new sound is a bug, fix it.
3. If the new sound is what you wanted, store it as the reference and commit
   the reference with the change, so the diff shows that the sound changed on
   purpose:

   ```sh
   ./scripts/test.sh --case nylon-pluck --update
   git add tests/audio/reference/nylon-pluck.json
   ```

Run `--update` with no `--case` to refresh every reference, for example after
a change that's meant to alter every patch slightly.

## What's compared

Storing WAV files would bloat the repository, and two renders on different
machines are rarely identical to the bit. Instead, each render is reduced to a
fingerprint (`tests/audio/reference/*.json`): every 50 ms, the level of the
mid and side signals and the energy in 29 third-octave bands from 25 Hz to
16 kHz, in dB, rounded to 0.1 dB, one frame per line. A changed filter,
envelope, tuning, delay time, stereo image, or a node that went silent shows
up in it, and in the diff when the reference is updated.

A case passes when:

- the output has no NaN or infinite samples,
- the overall loudness is within `loudnessDb`,
- in all but `framesAllowed` of the frames louder than `floorDb`, the mid and
  side levels are within `levelDb` and every band within `bandRangeDb` of
  that frame's loudest band is within `bandDb`.

The defaults are in `tests/audio/cases.json` (0.25 dB loudness, 0.5 dB level,
0.75 dB per band, 2% of frames). They catch a half-dB level change on one
channel, a filter moved by two semitones or a delay time changed by 10 ms,
and pass a 0.25 dB tweak. A case can override any
of them with its own `"tolerance"`.

Renders are reproducible: the Random node normally seeds itself from the
clock, but the tests pass `--seed 1`, which makes its noise the same on every
run (the plugin itself is unaffected). Every test renders at 48 kHz in
512-sample blocks.

## The same sound at any buffer size

A DAW calls the plugin with blocks of whatever size the user's buffer
setting gives, and some vary it from call to call. The engine splits every
block at each MIDI event and at every 64 samples of a fixed grid (see
"Pieces" in `docs/dev/NOTES_BY_CLAUDE.md`), so notes start on the exact sample
they were sent on and the output doesn't depend on where blocks begin.
`--block-sweep` checks it: each case at block sizes 32, 100 and 1024 must
match its render at 512. (Block sizes that are a multiple of 64 match
bit for bit; others match to within float rounding, about -100 dB.)

If this fails after a change, the change made something happen once per
`process()` call that changes the sound -- reading an input's first sample
for the whole call, say, or advancing a counter by calls rather than
samples. Read per sample, or only act when `BlockContext::startsOnGrid` is
true.

## Saving and reopening

`--roundtrip` checks the plugin state the way a DAW uses it. For each case
`gallium-render --roundtrip`:

1. loads the patch and moves every macro's host parameter to a new value,
   as automation would;
2. plays the input and saves the plugin state;
3. loads that state into a fresh instance and plays the same input again.

The two renders must be identical, sample for sample, and saving the
reopened instance must give back exactly the state it was loaded from. A
failure means something that affects the sound isn't saved or isn't
restored.

`gallium-render PATCH --newer-state-check` covers the other direction: a
project saved by a newer Gallium and opened in this one (see
[Compatibility](COMPATIBILITY.md)). It gives the plugin the patch as a newer
version would save it -- a format version this one can't read -- and checks
the plugin says so, saves it back byte for byte, stays silent with notes
playing, and lets it go once another patch is loaded or the patch is edited.
CI runs it on one demo patch.

## Effects

`gallium-render PATCH --switch-check` loads PATCH and every demo in turn for
20 seconds while an audio thread keeps playing. Nothing may crash, and every
macro must keep the value its patch saved.

`gallium-render PATCH --effects-check` checks the built-in effects
(`Resources/Effects`) and the effect chain before Audio Out, with PATCH as
the source. Every effect must load, have Left and Right in and out, and go
last in the chain when added; adding one twice must link to one saved
graph. The host must be told how late the chain is, which only Pitch Correction is,
and not while it's bypassed. With all of them chained, the patch must play sound, not NaN.
Each on its own, with its knobs as they come and all the way up, mustn't run
away when the sound going in is 24 dB too loud (`LoudCheck.cpp`).
Moving a pedal and removing one must keep the chain joined up. Then every
effect is bypassed, the patch is saved and reopened, and the chain must
still be there, still bypassed, and sound exactly like PATCH on its own.
The `effects` ctest and the test scripts run it on Nylon Pluck.

## Tail length

A host asks a plugin how long it can go on sounding after the input stops
(its tail), and uses that to decide when to stop processing it -- a too
short answer cuts off reverbs and echoes. Gallium works it out from the
patch (see "Tail length" in `docs/dev/NOTES_BY_CLAUDE.md`). `--tail` renders
each case only as far as a host would -- until the input ends plus the
reported tail -- and fails if the sound is still within 60 dB of its peak
there (DC ignored). A patch that plays by itself (Circuit Drums) reports an
unlimited tail, which passes. `gallium-render --tail-check` prints what
each node adds to the estimate.

## Packs

`gallium-render PATCH --packs-check` (the CTest case `packs`) works through
`Source/Graph/PackLibrary` in temporary folders: adding a pack, one that's
already there, someone else's with the same name, one put in the folder by
hand, and one file holding several; listing them, with and without a
`pack.json`; saving a pack back to a file; samples that travel with a pack;
moving the packs folder and renaming a pack's; and damaged files, files that
aren't packs, and zips that try to write outside their folder. It never
touches the packs of whoever runs it.

## Sounds

`gallium-render --sounds-check` (the CTest case `sounds`, and no patch needed)
works through what can happen to the audio files a patch plays
(`Source/Graph/Sounds`), in temporary folders: old patches with full paths; files
that are moved, deleted, changed, missing, damaged, over 200 MB or of a kind that can't
be played; two with one name, and names other systems can't have; a Sounds folder that can't
be written to, or is changed for another; undo, copies, backups, packs, patches
to share, and recordings. After each it checks that every file the user had is
still there, byte for byte.

## Wavetables

`gallium-render --wavetable-check` (the CTest case `wavetable`, and no patch
needed) checks that an Oscillator playing one has every harmonic at its level, at
pitches from 27 Hz to 11 kHz, and nothing in between; that no gliding note and no way
of moving WT Position clicks, whatever WT Blend is; which waves are read from all
sorts of files; that patches find, keep and miss their tables as they do their
sounds; that sounds are made into tables that hold their cycles; and that what the
waveform editor's Harmonics view is asked for is what's in the wave, in what the
Oscillator plays, and in the patch when it's saved and opened again. With `TIMING=1`
it prints how long tables take to build and play.

`--packs-check` covers tables in packs, sets of WAV files and their tags.

## Voices

`gallium-render --voices-check` (the CTest case `poly-voices`, and no patch needed)
holds more and more keys down and checks which of them a Poly Oscillator and Sampler
play: 8 when the patch doesn't say, or as many as it does, and always the newest.
Given fewer while they play, notes that are held go on without a click.

## Unison and stereo cables

`gallium-render --unison-check` (the CTest case `unison`, and no patch needed)
checks that one stereo cable through a node gives exactly, bit for bit, what two mono
ones through two of it give; that Unison is about as loud as one copy with any number
of them, as loud on one side as the other, the same on both at no Width, and the same
at any block size; that turning it up and down while a note plays doesn't click; and
that it's saved, but only in patches that use it.

## Warps

`gallium-render --warp-check` (the CTest case `warps`, and no patch needed) plays every
kind of warp on every waveform, on its own, with Poly and with Unison, and measures what
isn't a harmonic of the note: that's aliasing. It also checks that one that's just been
added changes nothing, that adding, moving, changing and taking them out doesn't click,
that the sound is the same at any block size, that an LFO's edges stay exact, that what
sets each goes with it, and that they're saved, but only in patches that have any.

## Moving knobs

`gallium-render --move-check` (the CTest case `moving-knobs`, and no patch needed)
adds an LFO and an Envelope to every kind of knob in every built-in patch. What's
added has to be wired up, overlap nothing, be in the right voice box or in none, and
leave every cable and box as it was. It also plays one of each to see how far they
take a Filter's Cutoff.

## Editing at random

`gallium-render --stress SEED[:STEPS]` (no patch needed) opens patches, some of them
damaged, and adds, wires, sets, deletes and undoes things at random, inside subgraphs
too, while another thread plays. Nothing may crash, what comes out has to be numbers,
and what's saved has to open as it was. With `--one-thread` it does the same thing every
time for a seed, which is how the CTest case `random-edits` runs it. It writes what didn't match to `stress-a.json` and `stress-b.json`
in the system's temporary folder, and the last damaged patch to `stress-damaged.json`.

It finds most when built with sanitizers, which is worth doing after changing how the
graph is edited or handed to the audio thread (GCC or Clang):

```sh
cmake -B build/asan -DCMAKE_BUILD_TYPE=Debug -DGALLIUM_BUILD_TOOLS=ON \
      -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-sanitize=vptr -O1" -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize=vptr -O1"
cmake --build build/asan --target gallium-render
for seed in $(seq 1 50); do ASAN_OPTIONS=detect_leaks=0 build/asan/.../gallium-render --stress $seed:1000; done
```

and the same with `-fsanitize=thread` for data races.

## New versions

`gallium-render --update-check` (the CTest case `update-notice`, and no patch
needed) checks which version is read out of GitHub's answer, or out of whatever
came instead; which of two versions is the newer one; and when Gallium asks, and
mentions what it heard. It doesn't go online.

## Arpeggiator

`gallium-render --arp-check` (the CTest case `arpeggiator`, and no patch
needed) plays one from a simulated host and checks every note it sends against
the sample it should start and end on: all its shapes, drawn patterns, rates,
swing and gate, at several tempos, sample rates and block sizes; chords struck
early, late and one key at a time; a host that stops, starts, jumps and loops,
splitting its blocks at the loop or not; one arpeggiator into another; and a
voice box following one.

## Audio to MIDI

`gallium-render --listen-check` (the CTest case `audio-to-midi`, and no patch
needed) plays signals into one and checks every note against the sample it
should start and end on, at several block sizes: drums by level, an LFO by
value, and made-up voices by pitch (a line without a breath, vibrato, low and
high notes, a key to keep to, and noise, which has none). A sine slides from 40 Hz
to 20 kHz and back in every key and scale: Heard has to be where the sine was, and
In Tune on each note of the scale and no other. It also checks that no note is left
on when its settings change or its cable goes, that a voice box follows it, and
that one with nothing to hear costs no extra cuts.

`gallium-render PATCH.json --tune-check` (the CTest case `pitch-correction`)
slides a sine through Pitch Correction in every key and scale, up through the
patch and down through the built-in effect, and measures every note that comes
out: over 12,000, each within 6 cents, or it fails. If you change either one's
Pitch Shift, or how the listener measures, this is what tells you whether it still
works.

## Resampling

`gallium-render --resample-check` (the CTest case `resample`, and no patch
needed) resamples demo patches as the editor does and compares what's played with
the patch as it was, at the recording's own key, reopened, and through a second
recording. It turns macros, by hand and by the host, changes the tempo, unplugs,
undoes and saves; works in subgraphs, voice boxes and behind a MIDI In that
transposes; and tries what can't be recorded, one made from itself, and damaged
files. It also plays a note, picks it out of what Keep that remembers, and checks
that the Sampler made of it plays the same.

`gallium-render --keep-check` (the CTest case `keep-that`) feeds the part that
remembers directly, with sound in which every sample is different, so nothing can
go missing or change places unnoticed: in memory and in its temporary file, with
silence left out, through changes of length and sample rate, while it plays back,
and with every thread running at once.

The regression case `recordings` plays Samplers that record parts of their own
patch, and one with its sound saved in the file.

## Macros

`gallium-render --macros-check` (the CTest case `macros`, and no patch needed)
links a macro to every input of every node: the input must follow it, and
still be linked after saving and reopening. Taken off the macro, or left
behind by a deleted one, the input must stay at the value it had; one that's
only for a signal, like a Gate, must go back to what it was.

## Real-time safety

The audio thread must never wait: no allocating or freeing memory, no
locking a mutex -- any of them can stall it for an unbounded time and cause
a click or dropout under load. `--rt` (Linux) runs each case through
`gallium-render --rt-check`, which replaces `malloc`, `free` and friends
and `pthread_mutex_lock` with versions that count calls made on the audio
thread, and plays on its own thread while another one does what a host and
the editor do meanwhile: moves parameters, saves the state, rebuilds the
graph, redraws custom waves, reloads samples, records new takes of whatever's
been resampled, and plays back what Keep that remembers. Besides the test cases it
runs a generated patch with a drawn wave and a sample, which no demo has.
A failure prints a stack trace of where each kind of call came from.

Spin locks (`juce::SpinLock`) are inline atomics, invisible to this; none
are left on the audio path -- data reaches the audio thread through
`GraphEngine`'s handoff or `Graph/RealtimeShared.h`. Keep it that way.

## CPU

Timing on a shared CI machine varies by tens of percent from run to run, so
`--cpu` counts instructions instead: each case plays 2 seconds of audio
under valgrind's callgrind, counting only inside `processBlock`, and the
count per second of audio is compared with `tests/audio/cpu-baseline.json`.
It's identical run to run. A case more than 15% more expensive fails; more
than 15% cheaper asks you to update the baseline.

Counts depend on the compiler and C library, so they're only compared when
the renderer reports the same `--build-info` as the baseline (it was made
with GCC 13.3 and glibc 2.39, matching CI's `ubuntu-24.04`); otherwise
`--cpu` just reports. When a change is meant to cost more, or CI's
toolchain moves on, update the baseline: `./scripts/test.sh --cpu --update`
on a matching machine, or download the `cpu-counts` artifact from a CI run
and commit it as `tests/audio/cpu-baseline.json`. CI also writes the counts
to the run's summary page.

## pluginval

[pluginval](https://github.com/Tracktion/pluginval) loads the built VST3
the way a host does and puts it through what hosts
do: many sample rates and block sizes, parameter changes from several
threads, saving and restoring state, bypass, and so on. CI runs it at the
strictest level (10) on all three platforms, three times in a random order
(some problems only show up after another test has run), without the editor
tests. To run it yourself, download it from its releases page and:

```sh
pluginval --strictness-level 10 --skip-gui-tests --randomise \
          --validate build/Gallium_artefacts/Release/VST3/Gallium.vst3
```

Run it a few times rather than with `--repeat`. Every repeat reuses the same
random numbers, so "Fuzz parameters" leaves Macro 1 at the same value each
time. JUCE's VST3 wrapper drops a change to the value it last passed on, even
if "Automation" has moved the parameter since, so now and then a repeat fails
with "Macro 1 not restored on setStateInformation" though nothing is wrong
with the plugin.

## Adding a case

Add an entry to `cases` in `tests/audio/cases.json`:

```json
{ "name": "my-patch", "patch": "demos/Instruments/My Patch.json", "notes": "chord-melody" }
```

- `notes`: the name of a stimulus in `stimuli`, or a list of
  `[startSeconds, note, velocity, lengthSeconds]`, played as MIDI.
- `input`: `"loop"` (saw-chord bursts, noise hits and a kick), `"voice"` (a
  buzz whose vowel moves), `"singing"` (that voice singing a line, slightly
  out of tune) or `"guitar"` (plucked strings, no amp), fed to the patch's
  audio input, for effects.
- `seconds`, `bpm`, `sampleRate`, `tolerance`: override the defaults.
- `comment`: what the case is for (not read by the tests).

Then run `./scripts/test.sh --case my-patch --update`, listen with
`--keep-audio`, and commit the new reference. Good cases are short and aim at
one behaviour each: a fast repeated note, a long release, a tempo-synced
delay, an extreme setting.

## gallium-render

```sh
gallium-render PATCH.json [-o OUT.wav] [--midi IN.mid] [--input IN.wav]
               [--seconds S] [--tail S] [--bpm B] [--sample-rate R]
               [--block N] [--float] [--seed N] [--fingerprint OUT.json]
               [--check] [-q]
```

It loads a patch (a file from `demos/`, or one saved from the plugin) exactly
as a DAW would restore it, plays the MIDI file and/or audio file through it,
and writes a 24-bit WAV (`--float` for 32-bit float). Without `--seconds` it
renders until the MIDI or input ends plus `--tail` (2 s). `--check` only loads
the patch. `--help` lists everything.

Exit codes: 0 done, 1 bad arguments, 2 the patch didn't load, 3 the output
contained NaN or infinite samples.

Because it builds from the same sources as the plugin, it's also handy for
rendering previews of patches and for profiling: it reports how many times
faster than real time a patch ran.

## Continuous integration

`.github/workflows/ci.yml` runs on every push to `main` and every pull
request, on Linux, macOS and Windows: it builds the plugin and
`gallium-render`, runs the checks above (the real-time and CPU ones on
Linux), then runs pluginval on the built plugin. Each run's built plugins are attached
to it under **Artifacts**, and so is the rendered audio when the audio tests
fail.

A run fails if any test fails on any of the three. The references were made
on Linux, and macOS and Windows match them. Different compilers can round
floating-point maths slightly differently, so if a future change leaves one
platform just past a tolerance while the others pass, listen to its rendered
audio from the run's artifacts; if it sounds the same, loosen that case's
`"tolerance"` in `tests/audio/cases.json`.

## The text view

`gallium-render --text-check` (the CTest case `text-view`, and no patch needed)
takes the text the Text view shows for each demo patch and:

- applies it to the patch it came from: nothing may change, positions and voice
  boxes included;
- lays it out as if pasted somewhere new: every voice box must hold the same
  nodes as before, and no two nodes may overlap;
- renames a node, so it counts as a new one: it must find a free place, in the
  voice box it's listed in, while everything else stays put.

## The nodes

`gallium-render --layout-check` (the CTest case `layout`, and no patch needed) draws
every form a node has in every built-in skin: nothing on it may lie over anything
else or stick out, and it must be as big as `Source/Graph/Arrange.cpp` says. No two
nodes of a built-in patch may overlap either. It also opens a patch laid out for the
narrower nodes there were before 0.1.5 and checks that it gets just the room it needs.

`gallium-render --keys-check` (the CTest case `keys`, and no patch needed) plays a
MIDI In's own keys: only that MIDI In plays, with its channel, range and Transpose,
no note is left stuck, and Keep that and a DAW hear what they should.

`gallium-render --off-check` (the CTest case `off`, and no patch needed) turns every
kind of node off and on while it plays, in and out of voice boxes. Off, a patch must
be exactly what it is without the node (or with an Envelope that has no shape). On
again, it must be exactly as if it had never been off. Neither may click, and both
must be saved.

## The filter's curve

`gallium-render --filter-check` (the CTest case `filter`, and no patch needed)
puts a click through every Type and Slope at several cutoffs, resonances and
sample rates, and compares the gain at eight frequencies with what
`FilterNode::getResponseDb()` says the editor should draw: within 0.1 dB. It
also drives a Cutoff with a slow wave and with an audio-rate one, in and out of
a voice box, and checks what the editor is told (`InputPort::getShown()`), then
does the same at several speeds with a clock of its own, so a slow computer
can't change the result.
