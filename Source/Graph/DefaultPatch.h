#pragma once

#include "NodeGraph.h"

namespace gallium
{

class AudioOutputNode;

/**
    Replaces `graph`'s entire contents with the starting patch: a small
    synth (MIDI In -> Oscillator and Envelope -> Math multiply -> Audio
    Out) that plays when a key is pressed and is silent otherwise, laid
    out around the canvas's own world centre (see CanvasGeometry.h).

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

/**
    Replaces `graph`'s contents with an empty patch: just an Audio Out, or,
    `withAudioInput`, an Audio In wired straight to it (for the effect,
    which then passes its input through until you build something). For
    "New patches start with: An empty patch" (Settings > Editing).
*/
AudioOutputNode* resetGraphToEmptyPatch (NodeGraph& graph, bool withAudioInput);

} // namespace gallium
