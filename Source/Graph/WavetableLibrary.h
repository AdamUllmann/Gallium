#pragma once

#include "../Nodes/Wavetable.h"
#include "Sounds.h"

#include <memory>
#include <vector>

namespace gallium::wavetables
{

/**
    Where wavetables come from.

    **Built in**: the files in the repo's Resources/Wavetables folder, compiled
    into the plugin (the GalliumWavetables binary data), listed in the order and
    categories index.json gives. A patch names one ("table": "Growl"), so what
    goes for the built-in samples goes for them: once released, one is never
    changed or removed. An improved one gets a new name.

    **Yours**: the audio files in your Wavetables folder, each in the category
    named after the folder it's in. **A pack's**: those in a folder called
    "Wavetables" in it (Graph/PackLibrary.h). A patch names either the way a
    Sampler does its file (Graph/Sounds.h).

    **The files** are what other synths make and read: a WAV with one wave after
    another, 2048 samples each, or as many as its "clm " chunk says. A shorter
    one is a single wave. Which waves a file is taken to hold can never change,
    or patches would. Any other sound can be made into a table (WavetableMaker.h),
    but that's done once, and saved.
*/

/** One to choose. */
struct Entry
{
    juce::String name;        // "Growl"
    juce::String category;    // "Vocal", or empty
    juce::String description; // one line, or empty
    juce::File file;          // unless it's built in
    bool isBuiltIn() const noexcept { return file == juce::File(); }

    /** What a patch would call it. */
    sounds::Reference getReference() const;
};

/** The built-in ones, each category's together. */
const std::vector<Entry>& builtIn();

/** What a new wavetable Oscillator plays. */
juce::String defaultName();

bool isBuiltIn (const juce::String& name);
std::shared_ptr<const Wavetable> builtIn (const juce::String& name);

/** Those in a folder, by name, each in the category named after the folder in it that it's in. */
std::vector<Entry> inFolder (const juce::File& folder);

/** Those a pack comes with. Its pack.json can list them ("wavetables", like its "patches"), in order. */
std::vector<Entry> inPack (const juce::File& packFolder);

/** Everything there is to choose from: the built-in ones, yours, and each pack's that has any. */
struct Section
{
    juce::String name;
    std::vector<Entry> tables;
    juce::File folder; // but for the built-in ones
    bool isPack = false;
};
std::vector<Section> sections();

/** Whether an audio file is a wavetable, rather than a sound to make one from. */
bool isWavetable (const sounds::Ptr& sound);

/** The table in an audio file. Shared while anything plays it. nullptr if this computer can't read it. */
std::shared_ptr<const Wavetable> from (const sounds::Ptr& sound);

/** Just the waves, waveSize samples each, as they are: for a picture, which is much quicker to make than a table. */
std::vector<float> wavesOf (const Entry& entry);

/** The table a patch has written out: [[0, 1, 0, -1], [1, 1, -1, -1]], each list
    one cycle with straight lines between its points. nullptr if it isn't that. */
std::shared_ptr<const Wavetable> fromLists (const juce::var& lists);

/** A table's waves as a WAV file that other synths read too: 32-bit float, with a "clm " chunk. */
juce::MemoryBlock toWav (const float* waves, int numWaves);

/** `size` samples that are one cycle, as Wavetable::waveSize of them, with the same harmonics. */
void stretchCycle (const float* cycle, int size, float* wave);

} // namespace gallium::wavetables
