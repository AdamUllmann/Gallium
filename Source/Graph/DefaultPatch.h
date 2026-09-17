#pragma once

#include "NodeGraph.h"

namespace gallium
{

class AudioOutputNode;

/**
    Replaces `graph`'s entire contents with the minimal, correct starting
    point for any patch: a single, unconnected Audio Out node, placed at
    the canvas's own world centre (see CanvasGeometry.h).

    Used both for the plugin's very first default patch
    (GalliumAudioProcessor's own constructor) and the editor's own "New"
    action (Editor::GraphEditorPanel), so both stay identical by
    construction rather than by two hand-written copies staying in sync
    -- if this function's own contract ever needs to change, there's
    exactly one place that does.

    Calls graph.clear() itself, so this is safe to call on an
    already-populated graph -- callers that need to do anything *around*
    that destruction first (GraphEditorPanel clears every macro's own
    host-parameter slot before the old macros are gone, the same
    discipline MacroParameterPool::clearAllSlots()'s own comment
    describes for every other place a graph gets wholesale-replaced) are
    responsible for that themselves, before calling this -- this
    function only ever touches `graph` itself, nothing else.

    Message-thread only, like every other NodeGraph-mutating call in
    this codebase. Returns the newly-created node so a caller that wants
    to keep a raw pointer to it (GalliumAudioProcessor's own
    defaultAudioOutput) can, without this function needing to know
    anything about who's calling it or why.
*/
AudioOutputNode* resetGraphToDefaultPatch (NodeGraph& graph);

} // namespace gallium
