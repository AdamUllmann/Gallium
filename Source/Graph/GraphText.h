#pragma once

#include "NodeGraph.h"
#include "GraphLibrary.h"

#include <functional>
#include <memory>

namespace gallium
{

class SubgraphNode;

/**
    What a parse needs to know beyond the text itself: the project's graph
    library, so a "Subgraph" node can be built from the definition it
    names (see Graph/GraphLibrary.h). With no library, a patch containing
    a Subgraph node fails to parse with a clear error rather than loading
    half a graph. `instantiating` is internal bookkeeping -- the chain of
    definitions currently being built, so a graph that (directly or
    indirectly) contains itself is reported instead of recursing forever;
    callers leave it null.
*/
struct GraphParseContext
{
    const GraphLibrary* library = nullptr;
    juce::StringArray* instantiating = nullptr;
};

struct ParsedGraphResult
{
    bool success = false;
    juce::String error;               // set when success is false
    std::unique_ptr<NodeGraph> graph; // only valid when success is true

    // A MIDI In added to bring a patch from before MIDI sockets up to date
    // (upgradeLegacyMidi()), if one was: a loader that sets positions
    // afterwards places it again once they're known.
    juce::String addedMidiInId;
};

/**
    Parses `text` (JSON -- see the "Text format" section of
    docs/dev/NOTES_BY_CLAUDE.md for the schema and examples) into a brand-new, self-contained NodeGraph.

    Never touches any existing graph -- everything is built into a fresh,
    private NodeGraph instance, and any failure partway through simply
    discards it. This is what guarantees a bad paste can't leave a
    half-built graph behind: the only way this function's caller ever sees
    a usable graph is via a fully-populated result.graph, only when
    result.success is true.
*/
ParsedGraphResult parseGraphFromText (const juce::String& text, const GraphParseContext& context = {});

/** The first file version with an Oscillator's Phase and Start Phase under those names. */
constexpr int newSocketNamesVersion = 9;

/**
    Until 0.1.4 an Oscillator's Start Phase was called Phase, which is now the
    name of another socket: the one for FM. Renames the cables and macros into
    it in a graph's JSON from before then, so the patch sounds as it did.

    `fileVersion` is that of the file it's in, for a graph that doesn't say its
    own. One without any version is text: nodes copied out of an older Gallium,
    if they have positions, or else written by hand, with the names as they are
    now. (A number for "phase" needs none of this: applyNodeProperty() always
    takes it as the Start Phase.)
*/
void useNewSocketNames (const juce::var& graph, int fileVersion = 0);

/** parseGraphFromText() for an already-parsed JSON object. applyLayout == false skips the fresh layered layout (for callers that overlay saved positions anyway -- see Graph/GraphState.h). */
ParsedGraphResult parseGraphFromVar (const juce::var& parsed, const GraphParseContext& context, bool applyLayout = true);

/**
    Builds a live Subgraph node `nodeId` from the library definition
    `definitionId`: parses the definition's content (positions included)
    into a fresh inner graph, recursively building any Subgraph nodes
    inside it, and records the node's baselineSignature. Fails -- with
    `error` set -- if there's no library, no such definition, the
    definition doesn't parse, or it contains itself.
*/
std::shared_ptr<SubgraphNode> instantiateSubgraph (const juce::String& nodeId, const juce::String& definitionId,
                                                   const GraphParseContext& context, juce::String& error);

/**
    Serialises `graph`'s structure -- nodes, their type-specific properties,
    and their connections -- to text. Node positions (Node::editorPosition)
    are deliberately not included: the text format describes the *graph*,
    not its on-screen arrangement. See parseGraphFromText(), which lays
    parsed nodes out fresh via layoutNodesInLayers() rather than trying to
    recover a layout the format never captured. A voice box, which is a frame
    round some nodes, says which ones ("nodes") instead of where it is.
*/
juce::String serializeGraphToText (const NodeGraph& graph);

/** One node's settings and on-node values, as the "properties" object a saved patch gives it (void if it has none). */
juce::var serializeNodeProperties (const Node& node);

/** `now`, a node's settings, with the ones that have gone back to normal since
    `before` written out: they're left out of what's saved, and applying that to
    another node wouldn't change them there. */
juce::var withThoseBackToNormal (const juce::var& now, const juce::var& before);

/** Applies a "properties" object to `node`, skipping any key in `skipKeys`. False (with `error`) at the first one it rejects. */
bool applyNodeProperties (Node& node, const juce::var& props, juce::String& error, const juce::StringArray& skipKeys = {});

/** The properties a voice's copy of a node leaves out: its sample or wavetable, which it shares instead. */
const juce::StringArray& sharedProperties();

/** A new node of the same type, same id, with the same settings -- one voice's copy (see VoiceGroup). Sampler copies share its sample. Not for Subgraph nodes (nullptr). */
std::shared_ptr<Node> cloneNodeForVoice (const Node& master);

/** serializeGraphToText() without the final JSON-to-string step. */
juce::var serializeGraphToRead (const NodeGraph& graph);

/** The same, but a voice box says where it is and not what's in it. */
juce::var serializeGraphToVar (const NodeGraph& graph);

/** What serializeGraphToRead() gives, as text, with its numbers as short as they can be. */
juce::String toReadableText (const juce::var& graph);

/** Just the nodes `only` says yes to, with the cables between them (but not
    those into a recording: InputPort::recorded) and what each macro turns among
    them. Without positions, so a voice box says which of them it holds. */
juce::var serializePartToVar (const NodeGraph& graph, const std::function<bool (const Node&)>& only);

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
    "Feedback loops" section of docs/dev/NOTES_BY_CLAUDE.md) is handled the same way graphviz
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
