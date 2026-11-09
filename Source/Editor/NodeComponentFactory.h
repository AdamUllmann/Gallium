#pragma once

#include "NodeComponent.h"
#include "MacroLinkController.h"
#include "../Graph/Node.h"

#include <functional>
#include <memory>

namespace gallium
{
class Project;
}

namespace gallium::editor
{

/** What a node component may need beyond its own node -- currently only the Subgraph node uses it (its graph's name and status, and the "Open" button). */
struct NodeComponentContext
{
    gallium::Project* project = nullptr;
    std::function<void (const juce::String& subgraphNodeId)> openSubgraph;
};

/**
    Creates the right NodeComponent subclass for a node, so each node type
    can grow its own inline controls (see OscillatorNodeComponent) while
    falling back to a plain NodeComponent -- title and ports only -- for any
    type that doesn't have one yet.

    linkController is threaded through to whichever node types have
    macro-linkable sliders (Filter, Range, Delay, Oscillator) -- see
    MacroLinkableSlider -- so every slider anywhere on the canvas shares
    the same "which macro is armed right now" state without each node
    component needing its own private channel back to NodeGraphCanvas.
*/
std::unique_ptr<NodeComponent> createNodeComponent (gallium::Node& node, MacroLinkController& linkController, const NodeComponentContext& context);

} // namespace gallium::editor
