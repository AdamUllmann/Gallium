#pragma once

#include "PatchLibrary.h"

#include <juce_core/juce_core.h>

#include <optional>
#include <vector>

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
          "name": "Night Shift",
          "author": "Someone",
          "description": "Thirty sounds for working late.",
          "packversion": "1.0",
          "patches": [
            { "file": "Bass/Low Tide.json", "category": "Bass", "description": "A slow sub." }
          ]
        }

    Every key but "format" and "version" is optional, a key this Gallium
    doesn't know is ignored (and kept by exportTo()), a patch that's listed
    but missing is skipped, and one that's there but not listed goes after
    the listed ones. "version" is the format's, raised only if a later
    Gallium changes what an existing key means; "packversion" is the pack's.

    A .galliumpack FILE is that folder, zipped. One can hold several packs:
    any zip with .galliumpack files (or pack folders) inside adds them all.

    A pack can carry its own samples, in any folder of it. A Sampler playing
    one is saved by where it is in the packs folder ("packsample": "Night
    Shift/Samples/Rain.wav") instead of by its full path, so the patch works
    wherever the pack is installed -- see referenceTo().

    Message thread only, except referenceTo(), fileFor(), folder() and
    setFolder().
*/
struct Pack
{
    juce::String name;          // its folder's name, once installed
    juce::String author, description, packVersion;
    juce::File folder;
    std::vector<patches::Patch> patches; // in order, each category's together

    juce::String describe() const; // "Night Shift 1.0 by Someone"
};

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

/** Whether a file (or folder) being dragged over Gallium looks like it holds packs: by its name only. */
bool mightHoldPacks (const juce::File& file);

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

    /** The installed pack that packs[index] would replace, if there is one. */
    std::optional<Pack> installedVersionOf (size_t index) const;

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

/** Moves an installed pack to the trash. */
juce::Result remove (const Pack& pack);

/** Writes an installed pack as a .galliumpack file, with a pack.json that matches the patches in its folder now. */
juce::Result exportTo (const Pack& pack, const juce::File& file);

/** Moves a pack's folder, to another drive too. False if it couldn't be, with the original left where it was. */
bool moveFolder (const juce::File& from, const juce::File& to);

/** Where a file in the packs folder is, from there: "Night Shift/Samples/Rain.wav". Empty for a file anywhere else. */
juce::String referenceTo (const juce::File& file);

/** The file a reference means on this computer (whether it's there or not). */
juce::File fileFor (const juce::String& reference);

} // namespace gallium::packs
