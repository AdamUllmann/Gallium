#pragma once

#include "NodeComponent.h"
#include "MacroLinkController.h"
#include "../Graph/Node.h"

#include <functional>
#include <memory>

namespace gallium
{
class Project;
namespace resample { struct Sound; }
}

namespace gallium::editor
{

/** What a node component may need beyond its own node: the Subgraph node's graph, its name and status, and the "Open" button; and where a sound is, to resample it. */
struct NodeComponentContext
{
    gallium::Project* project = nullptr;
    std::function<void (const juce::String& subgraphNodeId)> openSubgraph;

    /** The way to the graph shown, in `project` (a GraphPath). */
    juce::StringArray path;

    /** "Resample" was chosen for a sound in that graph. */
    std::function<void (const gallium::resample::Sound&)> onResample;

    /** The last key played, or -1: what a recording is made at to begin with. */
    std::function<int()> getLastKey;

    /** Asks for a pack file to add. */
    std::function<void()> addPack;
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
