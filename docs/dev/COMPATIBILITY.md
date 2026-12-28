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
`macro1` to `macro16` (`Source/PluginProcessor.cpp`), each 0 to 1.

- Never remove one, change its ID, or change its range.
- New parameters may be added after the existing ones.
- Names (what the DAW displays) may change.

**Audio buses.** Stereo out, and an optional mono or stereo input. Never
remove a bus or a layout that's supported now. Adding buses is possible, but
try it in several hosts first; some remember a plugin's bus layout in their
projects.

**Where user files live.** People can choose other folders for their
patches, packs, skins and backups (Settings > Files, saved as `patchesFolder`,
`packsFolder`, `skinsFolder` and `backupsFolder`), but these defaults are where
everyone else's files are; changing them would leave those behind:

| What | Where |
|---|---|
| Patches | `Documents/Gallium/Patches` |
| Packs | `Documents/Gallium/Packs` |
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
node's seed worked out from the take. A sound that can't be made again is saved
whole, under `recordings` at the top of the file, as FLAC in base64 with its
`rate`, `peak` and `after`. Keep reading that for good.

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
loaded, its own pack comes first, whatever its folder is called.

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
