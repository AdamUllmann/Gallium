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
    // Parallel to `order`: true for a node that closes a feedback loop and
    // runs before what feeds it -- GraphEngine runs it as
    // processBeforeInput(), then finishDeferredInput() after everything else.
    std::vector<bool> deferInput;
    std::vector<size_t> deferredIndices;

    // EXPERIMENTAL: per-note groups in this sequence (see VoiceGroup.h).
    // Their members' places in `order` are taken by VoiceMemberNodes.
    std::vector<std::shared_ptr<VoiceGroup>> voiceGroups;

    bool valid = true;
    juce::String error;
};

} // namespace gallium
