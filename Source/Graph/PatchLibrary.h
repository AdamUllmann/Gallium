#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace gallium::patches
{

/**
    The patches the patch browser lists: the demos built into Gallium, and
    the patches you've saved in your patches folder. (And the packs you've
    added: PackLibrary.h.)

    The demos are the files in the repo's demos/ folder, compiled into the
    plugin (the GalliumDemos binary data), so they're there in every
    install; demos/index.json gives their order, category and one-line
    description.

    Your patches are the projects saved straight into
    Documents/Gallium/Patches (beside the Skins folder) -- where Save
    starts. Only files in the folder itself are listed: the folder Save
    writes beside each project (its graphs, one file each) isn't.
*/
struct Patch
{
    juce::String name;
    juce::String category;     // the list it's in: "Instruments", "Effects", "Tutorials", "Your patches", or its pack's name
    juce::String group;        // within a pack: "Bass", "Pads" (see PackLibrary.h)
    juce::String description;  // one line
    juce::String builtInText;  // a demo's project text
    juce::File file;           // or a saved patch's file

    bool isBuiltIn() const noexcept { return file == juce::File(); }

    /** Stays the same across refreshes, to remember which one is loaded. */
    juce::String key() const { return isBuiltIn() ? "demo:" + name : "file:" + file.getFullPathName(); }
};

std::vector<Patch> demos();

/** Documents/Gallium/Patches, made if it isn't there. */
juce::File userFolder();

/** Documents/Gallium/Patches: userFolder() unless another was chosen (Settings > Files). */
juce::File defaultUserFolder();

/** Makes userFolder() `folder` (created if missing); a default File goes back to defaultUserFolder().
    Set by the settings (Editor/Settings.cpp), which this code doesn't otherwise know about. */
void setUserFolder (const juce::File& folder);

/** The patches in userFolder(), alphabetically. */
std::vector<Patch> userPatches();

/** Whether a .json file is something Load would take: a project, a single graph, or an older patch. Reads the whole file. */
bool looksLikePatch (const juce::File& file);

} // namespace gallium::patches
