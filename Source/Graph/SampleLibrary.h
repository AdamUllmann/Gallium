#pragma once

#include "../Nodes/SamplerNode.h"

#include <memory>

namespace gallium::samples
{

/**
    The samples built into Gallium: the .ogg files in the repo's
    Resources/Samples folder, compiled into the plugin (the GalliumSamples
    binary data), named by their file name without the extension
    ("Tape Flute"). Resources/Samples/SOURCES.md says where each one comes
    from: only the public domain, or made for Gallium.

    A Sampler refers to one by name (SamplerNode::loadBuiltIn(), "sample"
    in a patch), so the audio isn't copied into every project that uses
    it. That makes the names a promise: a built-in sample, once released,
    is never changed or removed, or projects that use it would change or
    fall silent. An improved recording gets a new name.

    Broken once, in 0.1.2: "Grand Piano" was a recording that asked for a
    credit in everyone's music. The name still works, isn't in names(), and
    plays the same notes from the piano that replaced it.
*/

/** Every built-in sample's name, sorted. */
juce::StringArray names();

/** Whether `name` is a built-in sample. */
bool exists (const juce::String& name);

/**
    The decoded audio of built-in sample `name`, or nullptr if there's no
    such sample (or it can't be decoded). Message thread. Decoded once and
    shared while anything still uses it, so every Sampler (and every voice
    of one) playing the same sample shares one copy.
*/
std::shared_ptr<const SamplerNode::LoadedSample> load (const juce::String& name);

/** The same for an audio file, whole, at its own rate; nullptr if it can't be
    read. Also decoded once and shared, for as long as the file doesn't change. */
std::shared_ptr<const SamplerNode::LoadedSample> loadFile (const juce::File& file);

} // namespace gallium::samples
