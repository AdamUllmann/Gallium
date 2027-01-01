#pragma once

#include "../Graph/Node.h"

namespace gallium
{

/**
    A note on the canvas: text a patch's author writes to explain what a
    part does, or why a value or range was chosen. No sockets, no sound;
    the audio thread never reads it. Saved as "text". Resizable, like the
    Visualizer (Node::editorWidth/editorHeight).
*/
class CommentNode : public Node
{
public:
    explicit CommentNode (juce::String nodeId) : Node (std::move (nodeId), "Comment") {}

    void process (const BlockContext&) override {}
    bool canBeOff() const noexcept override { return false; }

    juce::String text; // message thread only
};

} // namespace gallium
