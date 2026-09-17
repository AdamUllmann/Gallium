#include "DefaultPatch.h"
#include "CanvasGeometry.h"
#include "../Nodes/AudioOutputNode.h"

namespace gallium
{

AudioOutputNode* resetGraphToDefaultPatch (NodeGraph& graph)
{
    graph.clear();

    auto out = std::make_shared<AudioOutputNode> ("out-1");

    // Placed at the canvas's world centre (not literal (0,0)) so a fresh
    // patch has room to pan in every direction from the moment it's
    // shown, rather than starting jammed into one corner of the
    // canvas's valid (non-negative) coordinate range -- see
    // CanvasGeometry.h's own comment.
    out->editorPosition = { canvasWorldCenter, canvasWorldCenter };

    auto* outPtr = out.get();
    graph.addNode (out);

    // Deliberately nothing else -- a fresh patch starts silent (an
    // unconnected AudioOutputNode's own inputs resolve to their default
    // constant of 0, same as any other node's unconnected input) rather
    // than demonstrating anything on its own.
    return outPtr;
}

} // namespace gallium
