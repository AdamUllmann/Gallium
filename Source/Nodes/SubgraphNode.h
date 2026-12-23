#pragma once

#include "../Graph/Node.h"
#include "../Graph/NodeGraph.h"
#include "GraphIONodes.h"

#include <memory>
#include <vector>

namespace gallium
{

class SubgraphNode;

/**
    A graph used as a node. Each Subgraph node owns its own live copy of
    the graph it was created from (its *inner graph*) -- its own node
    objects, so its own oscillator phases, delay lines and sampler
    playheads -- built from a named definition in the project's
    GraphLibrary (see Graph/GraphLibrary.h). Two Subgraph nodes made from
    the same saved definition are *linked*: same content, independent
    audio state. Editing inside one is detected and forks it onto a
    private draft copy, leaving the others linked to the saved original
    (see Graph/Project.h for that whole lifecycle -- nothing in this class
    knows about drafts or saving).

    Sockets, in order:
      inputs  = one per Graph Input inside (sorted by order, then id),
                then one per macro inside (in the inner graph's own macro
                order) -- the macros are what the editor draws as the
                coloured knobs stacked on the node;
      outputs = one per Graph Output inside (sorted by order, then id).
    Every socket also has a stable *key* ("in:<nodeId>", "macro:<macroId>",
    "out:<nodeId>") so renaming something inside never loses a cable, and
    rebuilding the socket list can carry existing cables across by key.

    AUDIO: the engine doesn't run a subgraph as a black box. NodeGraph::
    compile() flattens every subgraph into the one topologically sorted
    RenderSequence (see its own comment), in this shape:

        SubgraphInputStage -> [inner nodes, in dependency order] -> SubgraphNode

    The stage resolves this node's inputs once per block and writes them
    straight into the inner Graph Input nodes' output buffers and the
    inner macros' per-sample signals; this node's own process() then
    copies each inner Graph Output's resolved input into the matching
    output buffer. Because everything is in one sort, a feedback loop that
    leaves a subgraph, goes through a Delay in the parent and comes back
    in sorts exactly as it would if the subgraph's nodes were placed
    inline, with no extra block of latency for crossing the boundary.

    THREADING: everything the audio thread touches here (outputNodes,
    the stage and its targets) is fixed at construction and never
    mutated afterwards. A change to the inner graph's *interface* (a
    Graph Input/Output or macro added, removed or reordered) never edits
    this object's port vectors in place -- syncInterface() builds a
    replacement SubgraphNode with the new sockets, carries every cable
    and constant across by key, and swaps it into the parent graph,
    while the old one stays alive inside any RenderSequence still in
    flight (RenderSequence holds shared_ptrs for exactly this reason).
    Pure renames are applied in place (InputPort/OutputPort::name is
    never read by the audio thread).
*/
/** One entry per input socket of a Subgraph node, in the same order: exactly one of the two is set. Held by shared_ptr so a Graph Input node or macro deleted from the inner graph stays alive for as long as a RenderSequence still in flight on the audio thread can reach it through the stage. */
struct SubgraphInputTarget
{
    std::shared_ptr<GraphInputNode> graphInput;
    std::shared_ptr<Macro> macro;
};

class SubgraphInputStage;

class SubgraphNode : public Node
{
public:
    /** The interface a given inner graph *would* give a Subgraph node -- computed fresh from the inner graph, and compared against the node's current sockets by syncInterface(). */
    struct Interface
    {
        struct Input
        {
            juce::String key, name;
            float defaultValue = 0.0f;
            bool midi = false; // a MIDI Graph Input: the socket is a MIDI socket
            SubgraphInputTarget target;
        };

        struct Output
        {
            juce::String key, name;
            std::shared_ptr<GraphOutputNode> node;
        };

        std::vector<Input> inputs;
        std::vector<Output> outputs;
    };

    static Interface computeInterface (const NodeGraph& innerGraph);

    SubgraphNode (juce::String nodeId, juce::String definitionId, std::shared_ptr<NodeGraph> innerGraph);

    void prepare (double newSampleRate, int newMaxBlockSize) override;
    void process (const BlockContext& ctx) override;
    void reset() override {}

    // -- Message-thread model --

    /** Which GraphLibrary definition this node was made from (or, once edited, its private draft). */
    const juce::String& getDefinitionId() const noexcept { return definitionId; }
    void setDefinitionId (const juce::String& newId) { definitionId = newId; }

    NodeGraph& getInnerGraph() const noexcept { return *inner; }
    const std::shared_ptr<NodeGraph>& getInnerGraphShared() const noexcept { return inner; }

    /** The stage node that feeds this node's inputs into the inner graph -- compile() schedules it. */
    const std::shared_ptr<SubgraphInputStage>& getInputStage() const noexcept { return stage; }

    /** Inner Graph Output nodes, parallel to `outputs` -- compile() orders this node after all of them. */
    const std::vector<std::shared_ptr<GraphOutputNode>>& getOutputNodes() const noexcept { return outputNodes; }

    /** Sockets backed by an inner Graph Input come first in `inputs`, macros after -- this is where the split is. */
    int getNumSignalInputs() const noexcept { return numSignalInputs; }

    const juce::String& getInputKey (int index) const { return inputKeys.getReference (index); }
    const juce::String& getOutputKey (int index) const { return outputKeys.getReference (index); }

    /** The inner macro behind input socket `index`, or nullptr if that socket is a Graph Input one. Looked up by key each call, so it's always the live object. */
    Macro* getMacroForInput (int index) const;

    /** Its inner graph plays once per note,
        `voices` at a time -- see NodeGraph::collectVoiceGroups(). */
    std::atomic<bool> perNote { false };
    std::atomic<int> voices { 8 };
    std::atomic<bool> restrike { true }; // see NodeGraph::VoiceBox
    std::shared_ptr<std::atomic<int>> playing = std::make_shared<std::atomic<int>> (0);

    /** Bypass: each output gives the input in the same position (Left in
        to Left out, and so on) instead of what the inner graph makes, and
        an output with no input to match is silent. The inner graph keeps
        running, so a reverb's tail or a delay's echoes are still there
        when bypass is turned off. Switching crossfades over 10 ms. */
    std::atomic<bool> bypassed { false };

    /** Snapshot of the inner graph's canonical text taken when this instance was last in sync with its definition -- see Project::detectEdits(). */
    juce::String baselineSignature;

    enum class SyncResult { unchanged, renamed, rebuilt };

    /**
        Brings this node's sockets in line with its inner graph's current
        Graph Inputs/Outputs/macros. Renames are applied in place
        (SyncResult::renamed: repaint, nothing else needed). Anything
        structural builds a replacement node, carries every input's
        source/constant/MIDI/macro state and every downstream cable across
        by key (a socket that no longer exists simply drops its cable),
        and swaps it into `parent` under the same id -- SyncResult::rebuilt,
        and the caller must rebuild the audio engine and refresh any
        canvas showing `parent`. Message-thread only.
    */
    static SyncResult syncInterface (NodeGraph& parent, const juce::String& nodeId);

    /**
        Puts `replacement` where `oldNode` is in `parent` (same id): copies
        its position/size (and its baselineSignature, if `replacement` has
        none of its own), carries every input socket's state across by key,
        prepares it, then repoints every cable that read from `oldNode`'s
        outputs -- by key, dropping any whose socket no longer exists. Used
        for interface changes and for reverting an edited instance back to
        its saved graph. The caller rebuilds the audio engine afterwards.
    */
    static void swapInto (NodeGraph& parent, SubgraphNode& oldNode, std::shared_ptr<SubgraphNode> replacement);

private:
    void buildFromInterface (const Interface& iface);

    juce::String definitionId;
    std::shared_ptr<NodeGraph> inner;
    std::shared_ptr<SubgraphInputStage> stage;
    std::vector<std::shared_ptr<GraphOutputNode>> outputNodes;
    juce::StringArray inputKeys, outputKeys;
    int numSignalInputs = 0;
    float bypassAmount = 0.0f; // audio thread: 0 = the inner graph's outputs, 1 = the inputs, moving towards `bypassed`
    bool playedYet = false;    // audio thread
};

/** Feeds a Subgraph node's resolved inputs into its inner graph, once per block, scheduled before any inner node that reads them -- see SubgraphNode's own comment. */
class SubgraphInputStage : public Node
{
public:
    using Target = SubgraphInputTarget;

    SubgraphInputStage (SubgraphNode& ownerNode, std::vector<Target> targetsInOrder);

    void prepare (double newSampleRate, int newMaxBlockSize) override;
    void process (const BlockContext& ctx) override;

    /** True if this stage already feeds exactly the objects `iface` would -- see SubgraphNode::syncInterface(). */
    bool hasSameTargets (const SubgraphNode::Interface& iface) const;

private:
    SubgraphNode& owner;
    std::vector<Target> targets;
};

} // namespace gallium
