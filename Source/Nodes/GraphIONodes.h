#pragma once

#include "../Graph/Node.h"

#include <atomic>

namespace gallium
{

/**
    The two boundary nodes that give a subgraph its sockets (see
    Nodes/SubgraphNode.h). Placed *inside* a graph:

      - every Graph Input becomes an input socket on the Subgraph node
        that uses this graph, named after portName;
      - every Graph Output becomes an output socket, likewise.

    Sockets are ordered by `order` (ties broken by node id), not by where
    the nodes happen to sit on the canvas, so dragging nodes around never
    reshuffles a Subgraph node's sockets -- or the cables plugged into
    them. Renaming one renames the socket in place; adding, removing or
    reordering one rebuilds the Subgraph node's socket list, keeping
    every existing cable that still has somewhere to go (see
    SubgraphNode::syncInterface()).

    Both are legal in the root graph too, where nothing feeds them: a
    Graph Input there just outputs its own default value, and a Graph
    Output is a no-op. That's deliberate -- it means a graph can be built
    and auditioned at the top level and later reused as a subgraph without
    rewiring anything.
*/
class GraphInputNode : public Node
{
public:
    explicit GraphInputNode (juce::String nodeId);

    void process (const BlockContext& ctx) override;
    bool canBeOff() const noexcept override { return false; }

    // Message-thread only (read by the editor, the text format and
    // SubgraphNode's interface computation -- never by the audio thread).
    juce::String portName { "In" };
    int order = 0;

    // What this input outputs when nothing feeds it (root graph), and
    // the starting knob value of the matching socket on a newly placed
    // Subgraph node.
    std::atomic<float> defaultValue { 0.0f };

    // A MIDI input: its Subgraph node gets a MIDI socket for it, and its
    // output passes on whatever MIDI In that socket is wired to, to the
    // MIDI sockets inside -- so a subgraph can be a whole instrument.
    // Message thread (the output's kind is what the audio thread sees).
    bool isMidi() const noexcept { return midi; }
    void setMidi (bool shouldBeMidi);

    // Audio thread only: set by SubgraphInputStage after it has written
    // this block's value into `output`, consumed (and cleared) by this
    // node's own process() later in the same block. See process().
    bool fedThisBlock = false;

    OutputPort& output;

private:
    bool midi = false;
};

class GraphOutputNode : public Node
{
public:
    explicit GraphOutputNode (juce::String nodeId);

    /** No-op: the owning Subgraph node reads `input` itself, after this node's own position in the render order -- see SubgraphNode::process(). */
    void process (const BlockContext&) override {}
    bool canBeOff() const noexcept override { return false; }

    juce::String portName { "Out" };
    int order = 0;

    InputPort& input;
};

} // namespace gallium
