#pragma once

#include "NodeComponent.h"
#include "../Nodes/MathNode.h"

namespace gallium::editor
{

/** Inline operation selector, live on the Math node itself. */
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
};

} // namespace gallium::editor
