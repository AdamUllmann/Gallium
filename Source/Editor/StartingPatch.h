#pragma once

#include <JuceHeader.h>
#include "../Graph/Project.h"

namespace gallium::editor
{

/**
    What a new patch starts with -- Settings > Editing > "New patches start
    with": the starter synth, an empty patch, or a patch file of the
    user's. In Gallium FX the first two are the same: Audio In wired
    straight to Audio Out. Both the New button (GraphEditorPanel) and the plugin when it's
    newly added to a track (GalliumAudioProcessor) start this way, so the
    two never differ.

    The starter synth and the empty patch are built straight into `graph`,
    and nothing is returned. A patch file is returned loaded, for the
    caller to adopt as it adopts any loaded project; `graph` is untouched.
    If the file can't be loaded, the starter synth (Gallium FX: Audio In
    to Audio Out) is built instead and `problem` says why.

    Message thread only.
*/
std::optional<Project::LoadResult> buildStartingPatch (NodeGraph& graph, juce::String& problem);

/** What new patches start with, for a sentence: "the starter synth", "an empty patch", "Bass.json". */
juce::String describeStartingPatch();

} // namespace gallium::editor
