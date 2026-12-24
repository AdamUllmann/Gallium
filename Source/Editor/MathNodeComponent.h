#pragma once

#include "NodeComponent.h"
#include "PortNumberBox.h"
#include "../Nodes/MathNode.h"

namespace gallium::editor
{

/** The operation, and the number each input uses while nothing is wired into it. */
class MathNodeComponent : public NodeComponent
{
public:
    MathNodeComponent (gallium::MathNode& mathNode, MacroLinkController& linkController);

protected:
    int getExtraContentHeight() const override;
    juce::String getOverviewText() const override { return opBox.getText(); }
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    gallium::MathNode& math;

    juce::ComboBox opBox;
    PortNumberBox numberA, numberB;
};

} // namespace gallium::editor
