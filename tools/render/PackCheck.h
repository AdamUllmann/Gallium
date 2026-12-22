#pragma once

#include <juce_core/juce_core.h>

/** gallium-render --packs-check: adding, listing, saving and refusing packs
    (Source/Graph/PackLibrary.h), in a temporary folder. `patchText` is any
    patch, to fill the packs with. Prints what's wrong; true if nothing is. */
bool checkPacks (const juce::String& patchText);
