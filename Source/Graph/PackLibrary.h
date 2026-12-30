#pragma once

#include "PatchLibrary.h"

#include <map>

#include <juce_core/juce_core.h>

#include <optional>
#include <vector>

namespace gallium::sounds { struct Sound; }

namespace gallium::packs
{

/**
    Patch packs: sets of patches that are added, listed and shared together.

    A PACK IS A FOLDER in your packs folder (Documents/Gallium/Packs). Every
    patch in it is listed in the patch browser under the folder's name,
    grouped by the folder it's in ("Bass", "Pads"). That's all a pack needs.
    A pack.json beside the patches adds who made it, a description, and the
    patches' order, groups and one-line descriptions:

        {
          "format": "gallium-pack",
          "version": 1,
          "id": "someone.night-shift",
          "name": "Night Shift",
          "author": "Someone",
          "website": "https://example.com/someone",
          "description": "Thirty sounds for working late.",
          "packversion": "1.0",
          "patches": [
            { "file": "Bass/Low Tide.json", "category": "Bass", "description": "A slow sub." }
          ]
        }

    A pack can bring wavetables too: the WAV files in its "Wavetables" folder.
    An Oscillator's wavetable browser lists them under the pack's name, by the
    folders they're in (WavetableLibrary.h). pack.json can say more about them,
    as it does about patches:

          "wavetables": [
            { "file": "Wavetables/Growls/Jaw.wav", "category": "Growls", "description": "Opens and snaps shut." }
          ]

    Every key but "format" and "version" is optional, a key this Gallium
    doesn't know is ignored (and kept by exportTo()), a patch that's listed
    but missing is skipped, and one that's there but not listed goes after
    the listed ones. "version" is the format's, raised only if a later
    Gallium changes what an existing key means; "packversion" is the pack's.
    "website" is the maker's page or shop, shown as a link above the patches.
    "id" isn't used yet: it never changes, so that a later Gallium can tell
    it's the same pack whatever it's called by then.

    A .galliumpack FILE is that folder, zipped. One can hold several packs:
    any zip with .galliumpack files (or pack folders) inside adds them all.

    A pack carries the sounds its patches play (Sounds.h). A patch in it can
    just name one ("file": "Rain.wav") that's beside the patch, in a "Sounds"
    folder there, or in one in the pack's own folder: that's where exportTo()
    puts any that were somewhere else. A Sampler in any patch can play a pack's
    sample from where it is in the packs folder, too ("packsample": "Night
    Shift/Samples/Rain.wav") -- see referenceTo().

    ONE PATCH sent to somebody, with its sounds, is a .galliumpack as well,
    whose pack.json has "kind": "patch" (writePatch()). Gallium opens that
    instead of adding it, and one from before 0.1.5 adds a pack of one patch.

    Message thread only, except referenceTo(), fileFor(), folder() and
    setFolder().
*/
struct Pack
{
    juce::String name;          // its folder's name, once installed
    juce::String author, description, packVersion;
    juce::String website;       // an address that's safe to show and open, or empty
    juce::File folder;
    std::vector<patches::Patch> patches; // in order, each category's together
    int numWavetables = 0;               // in its Wavetables folder: wavetables::inPack()
    bool isOnePatch = false;             // a patch somebody sent, rather than a pack: writePatch()

    juce::String describe() const; // "Night Shift 1.0 by Someone"
    bool isEmpty() const { return patches.empty() && numWavetables == 0; }
};

/** "36 patches and 12 wavetables". */
juce::String describeContents (int numPatches, int numWavetables);

inline const juce::String fileExtension { ".galliumpack" };

/** Where a removed or replaced pack goes, by the name this system gives it. */
inline const juce::String trashName {
   #if JUCE_WINDOWS
    "Recycle Bin"
   #else
    "Trash"
   #endif
};

/** Documents/Gallium/Packs. */
juce::File defaultFolder();

/** Where packs are kept: defaultFolder() unless another was chosen (Settings > Files). Not created until a pack is added. */
juce::File folder();

/** Makes folder() `newFolder`; a default File goes back to defaultFolder(). Set by the settings (Editor/Settings.cpp). */
void setFolder (const juce::File& newFolder);

/** The packs in folder(), alphabetically. */
std::vector<Pack> installed();

/** Whether a file (or folder) being dragged over Gallium looks like it holds packs or patches: by names only. */
bool mightHoldPacks (const juce::File& file);

/** Pack files lying in the packs folder or your patches folder. Someone put
    them there by hand to add them, as you do with other synths. */
juce::Array<juce::File> waiting();

/** Moves a file that was waiting() to "Added pack files" in the packs
    folder if its packs are in the lists now, and either way doesn't count
    it as waiting again. Does nothing to a file from anywhere else. */
void putAway (const juce::File& file, bool wasAdded);

/**
    The packs in a file, unpacked into a temporary folder beside the
    installed ones -- to look at before install() moves them into place.
    What isn't installed is deleted when this goes.

    `source` can be a .galliumpack, a .zip of packs, of pack folders or of
    plain patches (then it's one pack named after the file), or a folder
    holding any of those. Only patches, samples, pictures and text are
    unpacked: anything else in the file is left out, and so is anything
    that would land outside the pack.
*/
class Unpacked
{
public:
    explicit Unpacked (const juce::File& source);
    ~Unpacked();

    /** What was found, or none: then getError() says why. */
    const std::vector<Pack>& getPacks() const noexcept { return packs; }
    const juce::String& getError() const noexcept { return error; }

    /** The installed pack that packs[index] would replace, if there is one:
        the same name, and not from someone else (that one gets its maker's
        name in brackets, so both can stay). */
    std::optional<Pack> installedVersionOf (size_t index) const;

    /** Whether packs[index] is installed already, exactly as it is here. */
    bool isInstalled (size_t index) const;

    /** Moves packs[index] into the packs folder. An installed pack of the
        same name goes to the trash first, in case its patches were edited. */
    juce::Result install (size_t index);

private:
    void collect (const juce::File& dir, const juce::String& nameIfUnnamed, int depth);
    bool unpack (const juce::File& source, const juce::File& target);
    void add (Pack pack, const juce::String& nameIfUnnamed);

    juce::File staging;
    std::vector<Pack> packs;
    juce::String error;
    int stagedFolders = 0;
    juce::int64 bytesLeft, filesLeft;

    JUCE_DECLARE_NON_COPYABLE (Unpacked)
};

/** A web address somebody else wrote, if it's one to show and open: plain https. Otherwise empty. */
juce::String safeWebsite (const juce::String& address);

/** Whether a zip without patches is a set of wavetables: WAV files, as they're
    sold and shared for any synth. That isn't a pack. */
bool holdsWavetables (const juce::File& zipFile);

/** Puts the wavetables in one of those, and anything to read that came with
    them, in your Wavetables folder, in a folder named after the zip. Nothing
    that's there already is touched: a different file of the same name gets a
    number. */
juce::Result addWavetables (const juce::File& zipFile, juce::String& folderName, int& numAdded);

/** Moves an installed pack to the trash. */
juce::Result remove (const Pack& pack);

/** Writes an installed pack as a .galliumpack file, with a pack.json that
    matches the patches and wavetables in its folder now, and the sounds they play that are
    somewhere else (Sounds.h). The names of ones that can't be found are added
    to `missing`. */
juce::Result exportTo (const Pack& pack, const juce::File& file, juce::StringArray& missing);

/** Writes one patch, with the sounds it plays, as a .galliumpack to send to
    someone. An older Gallium adds it as a pack with one patch in it.
    `patchText` is the patch file, which names what's in `sounds`: a path in the
    pack, and what goes there. */
juce::Result writePatch (const juce::File& file, const juce::String& name, const juce::String& patchText,
                         const std::map<juce::String, std::shared_ptr<const sounds::Sound>>& sounds);

/** Moves a pack's folder, to another drive too. False if it couldn't be, with
    the original left where it was. (If only the original can't be deleted,
    because something has a file in it open, that's still a move.) */
bool moveFolder (const juce::File& from, const juce::File& to);

/** Where a file in the packs folder is, from there: "Night Shift/Samples/Rain.wav". Empty for a file anywhere else. */
juce::String referenceTo (const juce::File& file);

/** The file a reference means on this computer (whether it's there or not). */
juce::File fileFor (const juce::String& reference);

/** Points a patch's references to samples and wavetables at the pack the patch itself is in,
    where that has the sample: the pack's folder may have another name here
    than where the patch was made. `patchFolder` is where the patch is; one outside
    the packs folder changes nothing. */
void useOwnSamples (juce::var& patch, const juce::File& patchFolder);

} // namespace gallium::packs
