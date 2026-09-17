#pragma once

#include "NodeGraph.h"

#include <memory>

namespace gallium
{

struct ParsedGraphResult
{
    bool success = false;
    juce::String error;               // set when success is false
    std::unique_ptr<NodeGraph> graph; // only valid when success is true
};

/**
    Parses `text` (JSON -- see the README's "Text format" section for the
    schema and examples) into a brand-new, self-contained NodeGraph.

    Never touches any existing graph -- everything is built into a fresh,
    private NodeGraph instance, and any failure partway through simply
    discards it. This is what guarantees a bad paste can't leave a
    half-built graph behind: the only way this function's caller ever sees
    a usable graph is via a fully-populated result.graph, only when
    result.success is true.
*/
ParsedGraphResult parseGraphFromText (const juce::String& text);

/**
    Serialises `graph`'s structure -- nodes, their type-specific properties,
    and their connections -- to text. Node positions (Node::editorPosition)
    are deliberately not included: the text format describes the *graph*,
    not its on-screen arrangement. See parseGraphFromText(), which lays
    parsed nodes out fresh via layoutNodesInLayers() rather than trying to
    recover a layout the format never captured.
*/
juce::String serializeGraphToText (const NodeGraph& graph);

/**
    Arranges every node in `graph` into left-to-right layers by data-flow
    distance from its sources (a signal generator with nothing feeding into
    it) -- the same general approach graphviz's own `dot` layout engine
    uses for a directed graph (longest-path layering, then a barycenter
    sweep to order each layer and reduce how much cables between adjacent
    layers cross), rather than the plain fixed-width grid this used to be.
    A node with nothing feeding into it starts the leftmost layer; anything
    it feeds lands one layer to the right of it, and so on, so a patch
    reads left-to-right in roughly the same order the signal actually
    flows through it. A feedback loop closed through a Delay node (see the
    README's "Feedback loops" section) is handled the same way graphviz
    itself handles any cycle -- one edge in the loop is found and ignored
    for ranking purposes only, so the loop can't prevent every other node
    from being ranked at all; every original connection is still drawn
    once the graph is back on the canvas regardless.

    Centred near gallium::canvasWorldCenter, same as the plain grid this
    replaced. Used by parseGraphFromText() so freshly imported nodes start
    somewhere sensible; exposed separately in case a future "auto-arrange"
    UI action wants the same behaviour on an existing graph.
*/
void layoutNodesInLayers (NodeGraph& graph);

} // namespace gallium
