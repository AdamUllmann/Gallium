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
class ConstantNodeComponent : public NodeComponent,
                              private juce::Timer
{
public:
    ConstantNodeComponent (gallium::ConstantNode& constantNode, MacroLinkController& linkController);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;
    int getVisibleInputCount() const override { return 0; }

private:
    /**
        Widens the slider's range to include `value`: 0 to 1, 10, 100...,
        and the same below 0 once anything is negative. A Constant can be
        any number, but one range wide enough for all of them would make a
        volume of 0.7 impossible to drag (and very loud to try). Never
        narrows while the node is on screen.
    */
    void makeRoomFor (double value);
    void timerCallback() override; // keeps room for a macro's range

    gallium::ConstantNode& constant;

    MacroLinkableSlider valueSlider;
};

} // namespace gallium::editor
