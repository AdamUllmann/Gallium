#pragma once

#include "NodeComponent.h"
#include "MacroLinkController.h"
#include "../Graph/Node.h"

#include <memory>

namespace gallium::editor
{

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
std::unique_ptr<NodeComponent> createNodeComponent (gallium::Node& node, MacroLinkController& linkController);

} // namespace gallium::editor
