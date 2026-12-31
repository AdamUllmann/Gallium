#pragma once

#include "Node.h"
#include "VoiceGroup.h"

#include <memory>
#include <vector>

namespace gallium
{

/**
    A topologically-sorted, ready-to-run snapshot of the graph, compiled by
    NodeGraph::compile() on the message thread and published to the audio
    thread by GraphEngine.

    Nodes are held by shared_ptr (not raw pointer) so that a node which gets
    removed from the live NodeGraph model stays alive for as long as any
    in-flight RenderSequence on the audio thread still references it --
    otherwise a structural edit on the message thread could free memory the
    audio thread is mid-block-read from.
*/
struct RenderSequence
{
    std::vector<std::shared_ptr<Node>> order;

    // Every macro a port in this sequence may read (InputPort::macroSource is
    // a raw pointer): kept alive with the sequence, so replacing or clearing
    // the graph's macros can't free one the audio thread is still reading.
    std::vector<std::shared_ptr<const void>> macrosInUse;
    // Parallel to `order`: true for a node that closes a feedback loop and
    // runs before what feeds it -- GraphEngine runs it as
    // processBeforeInput(), then finishDeferredInput() after everything else.
    std::vector<bool> deferInput;
    std::vector<size_t> deferredIndices;

    // The nodes in `order` that play notes of their own accord: pieces are
    // cut where those start and end (Node::samplesToNextNote()). Usually none.
    std::vector<const Node*> noteSchedulers;

    // Every node of the graph it was made from, in `order` or not. A few in it
    // look at ones that aren't: a subgraph's input stage at the Subgraph node,
    // which is left out when all it feeds is a recording.
    std::vector<std::shared_ptr<const Node>> nodesInUse;

    // Nodes that aren't in `order`, because all they feed is a recording
    // (InputPort::recorded). Message thread.
    std::vector<const Node*> leftOut;

    // Per-note groups in this sequence (see VoiceGroup.h).
    // Their members' places in `order` are taken by VoiceMemberNodes.
    std::vector<std::shared_ptr<VoiceGroup>> voiceGroups;

    bool valid = true;
    juce::String error;
};

} // namespace gallium
