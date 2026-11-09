#pragma once

#include "GraphText.h"
#include "NodeGraph.h"

namespace gallium
{

/**
    Serialises `graph` for full plugin state save/restore (a DAW project
    save/reload, or an explicit host preset) -- everything
    Graph/GraphText.h's own serializeGraphToText() already captures (node
    types/ids, port constants/modes, connections, macros and their
    values), *plus* each node's on-screen position, its chosen size for a
    resizable node type, and each macro's own host-automation slot (see
    Graph/Macro.h's own comment on hostSlot for why that specifically
    belongs here and not in the portable, structural format).

    This is deliberately a separate format from serializeGraphToText()'s
    own, not a modification of it: the hand-editable text view exists to
    describe the graph's *structure*, and deliberately regenerates layout
    fresh every time specifically so it never has to reconcile a pasted
    graph's node count/shape against stale position data for nodes that
    may not even exist any more -- see GraphText.h's own comment on
    serializeGraphToText() for that reasoning in full. Plugin state
    restore has the opposite goal: the whole point is that a reloaded
    patch looks exactly like it did when it was saved, not just behaves
    the same, so position has to be part of it. Rather than duplicate
    serializeGraphToText()'s own (already tested) node/connection/macro
    logic to get that, this calls it directly and layers position data on
    top of the same JSON as a handful of extra per-node fields -- "what
    nodes/connections/macros exist" always goes through exactly one code
    path either way.
*/
juce::String serializeGraphState (const NodeGraph& graph);

/** serializeGraphState() without the final JSON-to-string step -- what project files and graph definitions store. */
juce::var graphStateToVar (const NodeGraph& graph);

/**
    The reverse of serializeGraphState(): parses `text` via
    parseGraphFromText() first -- so state data that's missing its
    position fields entirely (hand-edited, or from some future format
    version that dropped them) still loads with parseGraphFromText()'s
    own sensible fallback layout rather than failing outright -- then
    overwrites each node's editorPosition (and editorWidth/editorHeight,
    where present) with whatever this format's own additional fields
    specify. Same ParsedGraphResult contract as parseGraphFromText()
    itself: success/error/graph, and the returned graph is a fresh,
    self-contained instance that never touches any existing one.
*/
ParsedGraphResult parseGraphState (const juce::String& text, const GraphParseContext& context = {});

/** parseGraphState() for an already-parsed JSON object. */
ParsedGraphResult parseGraphStateVar (const juce::var& parsed, const GraphParseContext& context);

/**
    A canonical text form of `graph` used purely to answer "has this
    changed?": everything graphStateToVar() records (structure, values,
    layout), *except* each macro's own value and host slot. Inside a
    subgraph a macro's value is whatever the parent Subgraph node's knob
    is set to, so turning that knob mustn't count as editing the graph.
    See Project::detectEdits().
*/
juce::String computeGraphSignature (const NodeGraph& graph);

} // namespace gallium
