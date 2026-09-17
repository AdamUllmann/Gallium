#pragma once

#include "Node.h"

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

    bool valid = true;
    juce::String error;
};

} // namespace gallium
