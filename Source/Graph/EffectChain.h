#pragma once

#include "NodeGraph.h"

#include <vector>

namespace gallium
{

class AudioOutputNode;
class SubgraphNode;

/**
    The effect chain: the series of effect subgraphs just before a graph's
    Audio Out. Used by "Add effect before output" and by the board view,
    which shows exactly this and nothing else.

    It isn't stored anywhere. It's read from the graph every time, by
    walking back from Audio Out: while both of its inputs come from the
    first two outputs of one Subgraph node (output 0 into Left, output 1
    into Right) that has at least two audio inputs and two outputs, that
    node is a pedal, and the walk carries on from that node's first two
    inputs. Whatever the walk stops at is the *source*.

    So the graph stays the only truth, and anything a graph can do is
    still allowed: a chain that's patched around, split or fed back just
    reads as a shorter chain, with the rest counted as source.

    Every edit here rewires the graph directly (and moves nodes on the
    canvas to keep it readable left to right); the caller rebuilds the
    audio engine and refreshes whatever shows the graph. Message thread.
*/
namespace chain
{
    struct Chain
    {
        AudioOutputNode* output = nullptr;  // nullptr if the graph has no Audio Out
        std::vector<SubgraphNode*> pedals;  // signal order: front() is fed by the source
        Node* sourceLeft = nullptr;         // what's wired into the first pedal's (or Audio Out's) Left, if anything
        Node* sourceRight = nullptr;        // ... and Right

        int indexOf (const Node* node) const;
    };

    Chain find (const NodeGraph& graph);

    /** At least two inputs that take sound (not MIDI) and two outputs: what can be a pedal. */
    bool isEffectShaped (const SubgraphNode& node);

    /**
        Puts `node` (already in `graph`, not in the chain) into the chain at
        `index`: 0 is straight after the source, and the number of pedals
        (or -1) is last, just before Audio Out. Whatever fed that place
        feeds `node`, and `node` feeds what comes after. If only Left was
        fed (a mono source), it feeds both of `node`'s inputs. Moves
        what's after it on the canvas to the right to make room (but never
        a node that could be in a voice box).
        False if the graph has no Audio Out.
    */
    bool insert (NodeGraph& graph, SubgraphNode& node, int index);

    /** Takes a pedal out of the chain, joining what fed it to what it fed. The node stays in the graph, unwired. False if it isn't a pedal. */
    bool detach (NodeGraph& graph, SubgraphNode& node);

    /** Moves a pedal to `newIndex` in the chain. The pedals swap places on the canvas too. False if it isn't a pedal. */
    bool move (NodeGraph& graph, SubgraphNode& node, int newIndex);

    /** Room between neighbours on the canvas, in world units. */
    constexpr float spacing = 280.0f;
}

} // namespace gallium
