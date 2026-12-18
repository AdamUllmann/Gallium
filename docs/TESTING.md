# Testing

Gallium has two developer tools: `gallium-render`, which plays a patch offline
into a WAV file, and audio regression tests built on it, which notice when a
change to the code changes how the demo patches sound.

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

This builds `gallium-render` into `build-tests/` (your `build/` folder is left
alone), checks that every patch in `demos/` loads, then renders each test case
and compares it with its reference. The first run takes a few minutes; after
that, a run takes a few seconds plus whatever needs recompiling.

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
| `--list` | list the cases |

The tests are also registered with CTest, for a build configured with
`-DGALLIUM_BUILD_TOOLS=ON`: `ctest --test-dir build-tests -C Release`.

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

## Adding a case

Add an entry to `cases` in `tests/audio/cases.json`:

```json
{ "name": "my-patch", "patch": "demos/Instruments/My Patch.json", "notes": "chord-melody" }
```

- `notes`: the name of a stimulus in `stimuli`, or a list of
  `[startSeconds, note, velocity, lengthSeconds]`, played as MIDI.
- `input`: `"loop"` (saw-chord bursts, noise hits and a kick) or `"voice"`
  (a buzz whose vowel moves), fed to the patch's audio input, for effects.
- `seconds`, `bpm`, `sampleRate`, `tolerance`: override the defaults.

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
`gallium-render`, then runs the tests. Each run's built plugins are attached
to it under **Artifacts**, and so is the rendered audio when the audio tests
fail.

A run fails if any test fails on any of the three. The references were made
on Linux, and macOS and Windows match them. Different compilers can round
floating-point maths slightly differently, so if a future change leaves one
platform just past a tolerance while the others pass, listen to its rendered
audio from the run's artifacts; if it sounds the same, loosen that case's
`"tolerance"` in `tests/audio/cases.json`.
