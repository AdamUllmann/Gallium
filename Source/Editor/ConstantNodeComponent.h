#pragma once

#include "NodeComponent.h"
#include "MacroLinkableSlider.h"
#include "../Nodes/ConstantNode.h"

namespace gallium::editor
{

/**
    Inline value control, live on the Constant node itself. valueSlider is a
    MacroLinkableSlider wired to the node's own valueInput, the same pattern
    every other macro-linkable parameter in this project uses (see
    FilterNodeComponent's Cutoff/Resonance for the reference example).

    getVisibleInputCount() below unconditionally returns 0 -- valueInput is
    a real InputPort (see ConstantNode.h for why), but this node still has
    no *visible*, wireable input on the canvas: no port dot is drawn for
    it, and NodeGraphCanvas's own drag-to-connect hit-testing already walks
    only getVisibleInputCount() worth of ports, so a wire dropped anywhere
    on this node's body can never land on it either. Macro-linking still
    works despite that, since it goes through valueSlider's own drag-to-
    arm gesture (see MacroLinkableSlider), never through the port dot at
    all.
*/
class ConstantNodeComponent : public NodeComponent
{
public:
    ConstantNodeComponent (gallium::ConstantNode& constantNode, MacroLinkController& linkController);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;
    int getVisibleInputCount() const override { return 0; }

private:
    gallium::ConstantNode& constant;

    MacroLinkableSlider valueSlider;
};

} // namespace gallium::editor
