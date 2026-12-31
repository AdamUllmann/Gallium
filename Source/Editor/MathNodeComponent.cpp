#include "MathNodeComponent.h"

namespace gallium::editor
{

MathNodeComponent::MathNodeComponent (gallium::MathNode& mathNode, MacroLinkController& linkController)
    : NodeComponent (mathNode), math (mathNode), numberA (mathNode.inputA, linkController), numberB (mathNode.inputB, linkController)
{
    opBox.addItem ("Add", 1);
    opBox.addItem ("Subtract", 2);
    opBox.addItem ("Multiply", 3);
    opBox.addItem ("Divide", 4);
    opBox.addItem ("Modulo", 5);
    opBox.addItem ("Power", 6);
    opBox.setSelectedId ((int) math.getOperation() + 1, juce::dontSendNotification);
    opBox.onChange = [this]
    {
        math.setOperation (static_cast<gallium::MathNode::Operation> (opBox.getSelectedId() - 1));
    };
    addAndMakeVisible (opBox);
    addChildComponent (numberA); // these show themselves
    addChildComponent (numberB);

    updateSize();
}

int MathNodeComponent::getExtraContentHeight() const
{
    return 2 + 22 + 8;
}

void MathNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    for (auto* box : { &numberA, &numberB })
        box->setBounds (getInputLine (box == &numberA ? 0 : 1).withX (31).withWidth (64)
                            .withSizeKeepingCentre (64, PortNumberBox::height));

    area.reduce (8, 0);
    area.removeFromTop (2);
    opBox.setBounds (area.removeFromTop (22));
}

} // namespace gallium::editor
