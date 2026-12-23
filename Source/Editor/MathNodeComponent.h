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
    explicit MathNodeComponent (gallium::MathNode& mathNode);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    gallium::MathNode& math;

    juce::ComboBox opBox;
    PortNumberBox numberA, numberB;
};

} // namespace gallium::editor
