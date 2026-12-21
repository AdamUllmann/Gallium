#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace gallium::effects
{

/**
    The effects built into Gallium: the files in the repo's
    Resources/Effects folder, compiled into the plugin (the GalliumEffects
    binary data), listed in the order and categories index.json gives.

    Each one is an ordinary project file whose main graph is the effect,
    following one convention so effects can be chained the same way:
      - Graph Inputs Left and Right (in that order) and Graph Outputs
        Left and Right;
      - its controls are macros, so they're the knobs on its Subgraph node.

    Nothing refers to a built-in effect by name once it's used: adding one
    copies it into the project as a saved graph (Project::importGraphText()),
    so a project sounds the same whichever version of Gallium opens it,
    and changing an effect here never changes a song that already uses it.
*/
struct Effect
{
    juce::String name;         // the graph's own name: "Reverb"
    juce::String category;     // "Drive", "Modulation", "Time"...
    juce::String description;  // one line
    juce::String text;         // the project file's text
};

/** Every built-in effect, in index.json's order. Read once, then cached. */
const std::vector<Effect>& builtIn();

/** The categories, in the order they first appear. */
juce::StringArray categories();

} // namespace gallium::effects
