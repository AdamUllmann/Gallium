# Compatibility

Once a version of Gallium is released, people have it in their DAW projects,
have saved patches and skins with it, and have automated it. Every later
version has to keep all of that working. This page lists what that ties
down, and how to change things without breaking it.

The short version: **anything a release leaves on someone's machine is
permanent.** The code, the repository layout, the docs, the build and CI can
change freely.

## Never change

These are how a host finds Gallium again when it opens a saved project. Change
any of them and every project using Gallium loses it.

| What | Where | Value |
|---|---|---|
| Manufacturer code | `CMakeLists.txt`, `PLUGIN_MANUFACTURER_CODE` | `Galm` |
| Plugin codes | `GALLIUM_PLUGIN_CODE` | `Gal1` (Gallium), `Galf` (Gallium FX) |
| Bundle IDs | `GALLIUM_BUNDLE_ID` | `com.adamullmann.gallium`, `com.adamullmann.gallium-fx` |
| Instrument or effect, and MIDI input | `IS_SYNTH`, `NEEDS_MIDI_INPUT`, `AU_MAIN_TYPE` | as they are for each |

VST3 hosts know the plugin by an ID JUCE makes from the manufacturer and
plugin codes; Audio Unit hosts by the codes themselves. Keep the product names
(Gallium, Gallium FX) too: some hosts list and search plugins by name, and the
installed files are named after them. The vendor name (`COMPANY_NAME`) can be
changed, but hosts that sort by vendor will move Gallium in their lists.

**Host parameters.** DAW automation points at a parameter's ID. The macros are
`macro1` to `macro32` (`Source/PluginProcessor.cpp`), each 0 to 1. The last sixteen
came with 0.1.5; older versions open a patch that uses them, but can't automate them.

- Never remove one, change its ID, or change its range.
- New parameters may be added after the existing ones.
- Names (what the DAW displays) may change.

**Audio buses.** Stereo out, and an optional mono or stereo input. Never
remove a bus or a layout that's supported now. Adding buses is possible, but
try it in several hosts first; some remember a plugin's bus layout in their
projects.

**Where user files live.** People can choose other folders for their
patches, packs, sounds, wavetables, skins and backups (Settings > Files, saved as
`patchesFolder`, `packsFolder`, `soundsFolder`, `wavetablesFolder`, `skinsFolder` and
`backupsFolder`), but these defaults are where
everyone else's files are; changing them would leave those behind:

| What | Where |
|---|---|
| Patches | `Documents/Gallium/Patches` |
| Packs | `Documents/Gallium/Packs` |
| Sounds | `Documents/Gallium/Sounds` |
| Wavetables | `Documents/Gallium/Wavetables` |
| Skins | `Documents/Gallium/Skins` |
| Backups | `Documents/Gallium/Autosave` |
| WAV files dragged out of Gallium (songs play them from there) | `Documents/Gallium/Recordings` |
| Settings | `%APPDATA%\Gallium` (Windows), `~/Library/Application Support/Gallium` (macOS), `~/.config/Gallium` (Linux) |

## Saved files

Projects (in a DAW's session, and saved as files), patches, and graphs carry
`"format"`, `"version"` and `"savedby"` (the Gallium that wrote them). The
version is `projectFormatVersion` in `Source/Graph/Project.cpp`; skins have
their own (`Source/Editor/Skin.cpp`).

**Every later Gallium must open every earlier file, and play it the same.**

- When the way something is saved changes, keep reading the old form and
  convert it on load. `Source/Graph/MidiMigration.cpp` is an example: patches
  from before MIDI In nodes existed are rewired on load and sound the same.
- Never give an existing property, node type or value a new meaning. Add a new
  one instead.
- Never change the default of a saved property: a file that leaves it out
  would change.
- Gallium refuses a file with a node type or node property it doesn't know
  ("unknown type", "not a recognised property"), so a newer file is never
  half-loaded. Still, raise `projectFormatVersion` whenever a file can contain
  something older versions don't know or would read differently: a new node
  type, a new property, a new meaning. Older Gallium (from 0.1.0 on) then
  says "made with a newer version of Gallium, update to open it" instead.

**Built-in samples** (`Resources/Samples`) are saved by name (`"sample":
"Tape Flute"`), not copied into the file, so never change or remove one
once it's released: a project using it would change or fall silent. A better
recording goes in under a new name, and a patch that uses a new name needs a
new file version. The one exception was 0.1.1's "Grand Piano", removed in 0.1.2
because its licence asked for a credit in everybody's music. That name still
plays the same notes, on the piano that replaced it (`SampleLibrary.cpp`).

**Recordings** (from 0.1.4, file version 8). A Sampler that records part of its
patch saves only how: `root`, `beats` and `take`, and the cables into its `Left`
and `Right`. It's played again each time the patch opens, so everything that goes
for how a node sounds goes for its recordings too, and so does how they're made
(`Source/Graph/Resample.cpp`): the note held for exactly that long, a Random
node's seed worked out from the take. A sound that can't be made again was saved
whole in 0.1.4, under `recordings` at the top of the file, as FLAC in base64 with
its `rate`, `peak` and `after`. A host's project still holds a new one that way.
Keep reading that for good.

**Audio files** (from 0.1.5, file version 10; `Source/Graph/Sounds.h`). In a file, a
Sampler's `file` is a name: `"kick.wav"`, or `"Drums/kick.wav"`. Until then it was
a full path, which still opens, and is still written for a file that couldn't be
copied. A `recording` with a type (`"Bass recording.wav"`) is such a file too, one
that plays as a recording does: its samples are 32-bit float, and what's past the
end of the WAV's first loop is what came after it. A name is looked for in this
order, which can never change, or patches would play other sounds: beside the
patch; in `Sounds` there; the same two places in each folder above, up to its
pack's; then the user's Sounds folder, ones it was before, and the default one.

In a host's project, in copied nodes and in backups a sound goes by what's in it as
well: `"kick.wav|1f0c5a..."`, with FNV-1a of the file's bytes as 16 hex digits.
The bytes themselves are under `sounds` at the end of the text, in base64
(`data`), or for a file over 200 MB where it is (`path`). Those ids mean that very
sound: never settle for another with the same name. The rules users rely on: Gallium
never changes, replaces or deletes an audio file of theirs; a project has its own
copy of what it plays; and anything that can't be found or copied is said, never
left silent.

**Wavetables** (from 0.1.5, file version 10). An Oscillator whose `waveform` is
`wavetable` plays its `table`: a built-in one's name, which has no dot in it; a
file's name, looked for and carried just as a Sampler's is, but in folders called
`Wavetables`; or the waves themselves, each a list of points. `packtable` is one
in a pack, like `packsample`. Three things can't change once released:

- The built-in ones (`Resources/Wavetables`), like the built-in samples.
  `--wavetable-check` knows what's in each one that's been released. Add new ones to
  its list.
- Which waves a file is taken to hold (`Source/Graph/WavetableLibrary.h`): as
  many samples each as its `clm ` chunk says; or else 2048, if it's that many
  times a whole number, up to 256; or else one wave, if it's no longer than 4096.
- How `wtposition` and `wtblend` move through them (`WavetableScan`), and how a
  wave sounds at each pitch (`Source/Nodes/Wavetable.h`).

How a table is made *from* some other sound can change, since it's the result that's
saved. The files have nothing of Gallium's own in them, so that they work in other
synths and other synths' work here. Keep it that way.

**Poly's voices.** A Poly Oscillator or Sampler without `voices` (from 0.1.5, file
version 10) plays 8 notes at once, and a ninth takes the oldest one's place. Songs
depend on that, so 8 can't become some other default. New nodes start with 8 too.

**Unison** (from 0.1.5, file version 10). An Oscillator without `unison` plays one
copy and is exactly what it was. How many copies sound for each setting, how they're
spaced, panned and balanced (the tables in `Source/Nodes/Unison.cpp`) and what each
`spacing` and `stack` means can't change once released, nor can the defaults of
`spread`, `width`, `blend` and `phasespread`, as they're only written when they differ.
A better spacing would be a new name in the list.

**Warps** (from 0.1.5, file version 10). `warps` lists what kinds an Oscillator has, in
order, and `warp1` to `warp4` are how much of each, always written, as what does nothing
isn't the same for all of them. What each kind does to the wave at each amount
(`Warps::Stage` and `forward()` in `Source/Nodes/Warps.h`) can't change once released,
nor can how many there can be become fewer. A new kind is a new name in the list.
`sockets` only says which of Unison's sockets show without a cable.

**Stereo cables** (from 0.1.5). Whether a cable is stereo isn't in the file: it
follows from what's at its other end. A socket called Left or Right (or L or R) takes
that side, so those names in a subgraph matter. Nothing in patches from before is
stereo, so they sound as they did.

**Turned off** (from 0.1.5, file version 10): `"off": true`, and for a Subgraph its
`"bypass"`, which has been there since version 3. What a node does while it's off
(`Node::off` in `Source/Graph/Node.h`) is part of how a patch sounds, so it can't
change once released.

**Where nodes are** isn't part of the sound, except for which voice box they're in,
and that goes by their top left corner. So nodes can change size. Before 0.1.5 most
were 190 px wide, and now those with knobs are 240. A file that has no `nodewidth` was
laid out for the old ones, and `makeRoomForWidths()` (`Source/Graph/Arrange.cpp`)
moves its columns apart where they'd overlap, keeping their order, so each voice box
holds what it did. If they change again, write the new width there and do the same.

**A drawn waveform's points** (`wave`) can be past -1 and 1 in files from before
0.1.5: several harmonics turned up made them so. They're cut off flat on reading, as
they always were, or those patches would sound different. The editor no longer
makes shapes like that. The points are written with three decimals, and that has to
stay too: a voice box's voices get theirs through the same text, so more of them
would change how a shape typed in with four or five decimals plays in one.

**An Oscillator's Phase** (from 0.1.4, file version 9) is its FM. Until then that
was the name of what is now its Start Phase, so when an older file opens,
`useNewSocketNames()` (`Source/Graph/GraphText.cpp`) renames the cables and macros
into it. A number for `phase` is always the Start Phase, in any file: the new
Phase has none. It's the one saved name that ever got another meaning. Don't do
that again: to call a socket something else, change what the node shows
(`InputPort::otherName`, as in "Phase (FM)") and leave its name.

**Packs** (from 0.1.2) are sold and shared as files, so the format outlives
any one release. A `.galliumpack` is a zip of one folder, or of several, each
holding patches and perhaps a `pack.json` (`Source/Graph/PackLibrary.h`).
Every key in `pack.json` is optional but `"format": "gallium-pack"` and
`"version": 1`; keep reading that version for good, ignore keys it doesn't
know, and raise the version only for a pack older Galliums would get wrong. A
Sampler using a pack's own sample saves it as `"packsample": "Pack
Name/path/to/file.wav"`, found by the pack's folder name, so never change how
that name is made (`packs::fileFor()`). While a patch in a pack is being
loaded, its own pack comes first, whatever its folder is called. From 0.1.5 a patch in
a pack can also name a sound that's in it, like any other patch (above), and
`"kind": "patch"` in a `pack.json` means one patch that somebody shared, which
Gallium opens instead of adding. A pack's wavetables are the files in its
`Wavetables` folder, and `"wavetables"` in `pack.json` describes them as
`"patches"` does its patches.

**Inside a DAW,** an older Gallium that can't open the patch saved in a
project keeps it, untouched, and saves it back into the project unchanged, so
opening a project in an older version never destroys the patch. That instance
stays silent and says why, until the user starts or loads a patch of their own
there (`GalliumAudioProcessor::keepUnopenedState()`).

**Skins** warn about keys they don't know and otherwise ignore them, so new
skin settings can be added without raising the skin version. Never change
what an existing key means.

## Sound

Patches in people's songs have to sound the same in later versions, or their
songs change. The audio regression tests fail on any change in sound
([Testing](TESTING.md)), which is how you find out.

To fix or improve a node in a way that changes how existing patches sound,
keep the old behaviour for them and give the new one to new patches. Add a
property for it whose absence means the old behaviour (`"algorithm": 2`, say),
have new nodes created with the new value, and add a test case for each. Only
outright faults (noise, clicks, crashes, stuck notes) may be fixed for
everyone; say so in the changelog.

## Releases

- Version numbers are `MAJOR.MINOR.PATCH` ([Releasing](RELEASING.md)).
- Each download's install steps link to the manual as it was at that version's
  tag, so those links don't break when the docs move.
- Before a release, open a project and patches saved with the previous release
  in the new one, and check they load and sound the same.
- When upgrading JUCE to a new major version, check that the plugin's IDs,
  parameters and saved state are unchanged (pluginval and the state tests
  help).
