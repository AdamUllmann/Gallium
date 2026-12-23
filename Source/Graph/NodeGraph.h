#pragma once

#include "Node.h"
#include "Macro.h"
#include "RenderSequence.h"

#include <memory>
#include <vector>

namespace gallium
{

/**
    The mutable, message-thread-only model of the node graph: which nodes
    exist and how they're wired together. Never touched by the audio thread
    directly -- see GraphEngine, which compiles this into a RenderSequence
    and hands that across instead.
*/
class NodeGraph
{
public:
    Node& addNode (std::shared_ptr<Node> node);
    void removeNode (const juce::String& nodeId);

    /** Wires srcNode.outputs[outIdx] -> dstNode.inputs[inIdx], replacing any existing connection there. */
    /** Wires an output to an input. False (and nothing changes) if either
        doesn't exist, or if they don't match: MIDI only goes from a MIDI
        output into a MIDI socket, and nothing else goes into one (canConnect()). */
    bool connect (const juce::String& srcId, int outIdx, const juce::String& dstId, int inIdx);

    /** Whether `out` can feed `in`: both MIDI, or neither. */
    static bool canConnect (const OutputPort& out, const InputPort& in) noexcept
    {
        return (out.kind.load() == SignalKind::midi) == in.acceptsMidi;
    }
    void disconnect (const juce::String& dstId, int inIdx);

    /** Swaps `replacement` into the slot held by the node with `nodeId` (same position in getNodes()), returning the old node. Doesn't touch any connection -- see SubgraphNode::syncInterface(), the one caller, which rewires them first. */
    std::shared_ptr<Node> replaceNode (const juce::String& nodeId, std::shared_ptr<Node> replacement);

    /**
        Every node the audio engine will actually run for this graph,
        subgraphs included: each Subgraph node contributes its input stage,
        then its inner graph's runnable nodes (recursively), then itself.
        An Audio Out inside a subgraph is left out -- only the root graph's
        one reaches the host. Used by GraphEngine::rebuild() to prepare()
        everything compile() will schedule.
    */
    std::vector<std::shared_ptr<Node>> collectRunnableNodes() const;

    Node* findNode (const juce::String& nodeId) const;
    const std::vector<std::shared_ptr<Node>>& getNodes() const noexcept { return nodes; }

    /** Removes every node (and therefore every connection) and every macro. Message-thread only -- see GraphText.h for the one place this is used, a wholesale replace after a successful text-mode parse. */
    void clear();

    /** Generates an id of the form "prefix-N" that doesn't collide with any existing node. */
    juce::String generateUniqueId (const juce::String& prefix) const;

    /**
        Compiles the current graph into a RenderSequence via a two-pass
        topological sort: first with every connection as a normal ordering
        dependency, then -- only if that finds a cycle -- again, this time
        not counting a connection as a dependency if it feeds a node whose
        Node::breaksCyclesAsDelay() is true (Nodes/DelayNode.h is the only
        current example). A cycle that still can't be resolved even with
        that relaxation marks the returned sequence invalid (the engine
        goes silent) rather than crashing or guessing at an order.
        Message-thread only; the result is what gets handed to the audio
        thread. See the "Feedback loops" section of
        docs/dev/NOTES_BY_CLAUDE.md for the full
        reasoning. A loop closed through a Delay's audio input is exactly
        as long as the delay's own time (Node::processBeforeInput()), as
        long as that's at least one control piece (GraphEngine::
        controlInterval samples); a shorter loop runs that much longer.

        Subgraphs are flattened into the same sort rather than run as
        black boxes (see Nodes/SubgraphNode.h): a Subgraph node's input
        stage waits on whatever feeds the Subgraph node's inputs; inner
        Graph Input nodes, and inner nodes reading an inner macro, wait on
        the stage; the Subgraph node itself waits on its inner Graph
        Output nodes. Nothing else crosses the boundary, so a cable that
        leaves a subgraph and comes back in is ordered exactly as it would
        be if those nodes sat inline.
    */
    std::shared_ptr<RenderSequence> compile() const;

    /** Which nodes play once per note, and with how many voices -- see VoiceGroup. */
    struct VoiceGroupSpec
    {
        std::vector<Node*> members;
        int voices = 8;
        bool restrike = false;                     // see VoiceBox
        std::shared_ptr<std::atomic<int>> playing; // how many voices are sounding, for the editor (may be null)
    };

    /**
        A voice box: a frame on the canvas. Every node whose
        top-left corner is inside it plays once per note, `voices` at a
        time -- except nodes that only make sense once (MIDI In, Audio
        In/Out, Visualizer, Graph Input/Output, Subgraph), which stay
        shared wherever they sit. World coordinates, like
        Node::editorPosition. Message thread.

        restrike: a key struck again while its note still sounds gets a new
        voice, and the old one dies away. Without it (a file that doesn't
        say, as before 0.1.2) the same voice starts again from where it is,
        which clicks on anything percussive.
    */
    struct VoiceBox
    {
        juce::String id;
        juce::Rectangle<float> bounds;
        int voices = 8;
        bool restrike = true;
        std::shared_ptr<std::atomic<int>> playing = std::make_shared<std::atomic<int>> (0);
    };
    std::vector<VoiceBox> voiceBoxes;

    /** Puts an Arpeggiator between a MIDI In and everything that plays from
        it: the notes, and the note values (Pitch, Gate, Velocity, Note), now
        come from the Arpeggiator, and it's fed by the MIDI In. */
    void insertArpeggiator (const juce::String& arpId, const juce::String& midiInId);

    /** The other way round, before one is deleted: what it played goes back
        to what it was fed by. Does nothing to any other kind of node. */
    void takeOutArpeggiator (const juce::String& nodeId);

    /** Whether `node` can play per note at all (see VoiceBox). */
    static bool canPlayPerNote (const Node& node);

    /** The nodes inside `box` that play per note. */
    std::vector<Node*> nodesInVoiceBox (const VoiceBox& box) const;

    /** Every per-note group in this graph and the subgraphs in it. compile() turns each into a VoiceGroup. */
    std::vector<VoiceGroupSpec> collectVoiceGroups() const;

    // -- Macros -- see Macro.h. Deliberately untouched by compile(): a
    // macro never creates a node-to-node ordering dependency, only a
    // value InputPort::resolve() reads live, so nothing about the
    // topological sort needs to know macros exist at all.

    Macro& addMacro (std::shared_ptr<Macro> macro);

    /**
        Removes the macro and, first, reverts every InputPort currently
        attached to it (mode == InputSourceMode::macro, macroSource ==
        this macro) back to a plain constant -- a linear scan over every
        node's every input, not a reverse-lookup Macro itself maintains,
        because attachment/removal is a rare, message-thread-only UI
        action rather than anything audio-rate, so there's no real cost to
        keeping the simpler, harder-to-get-wrong approach. This is what
        guarantees macroSource can never dangle, and is also literally the
        feature this method exists to provide: "delete a macro, every
        parameter it was driving reverts to its own default colour/value".
    */
    void removeMacro (const juce::String& macroId);

    Macro* findMacro (const juce::String& macroId) const;
    const std::vector<std::shared_ptr<Macro>>& getMacros() const noexcept { return macros; }

    /** Generates an id of the form "macro-N" that doesn't collide with any existing macro. */
    juce::String generateUniqueMacroId() const;

    /**
        Attaches dstNode.inputs[inIdx] to macroId's live value, mapped
        through [rangeMin, rangeMax] -- replacing whatever source (a
        constant, a connection, MIDI, or a different macro) was there
        before, the same "one input, one source" replacement connect()
        itself already does. False (no-op) if macroId or dstId don't
        exist, or inIdx is out of range.
    */
    bool attachMacroToPort (const juce::String& macroId, const juce::String& dstId, int inIdx, float rangeMin, float rangeMax);

private:
    std::vector<std::shared_ptr<Node>> nodes;
    std::vector<std::shared_ptr<Macro>> macros;
};

} // namespace gallium
