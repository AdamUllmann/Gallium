#include "ConstantNodeComponent.h"

namespace gallium::editor
{

namespace
{
    // A wide but not absurd range for the on-node slider -- anything outside
    // this is still perfectly usable via text mode, which stores an
    // ordinary unclamped JSON number with no range restriction at all.
    constexpr double sliderRangeLimit = 100000.0;
}

ConstantNodeComponent::ConstantNodeComponent (gallium::ConstantNode& constantNode, MacroLinkController& linkController)
    : NodeComponent (constantNode), constant (constantNode), valueSlider (constant.valueInput, linkController)
{
    valueSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    valueSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 64, 20);
    setSliderCaption (valueSlider, "Value");
    valueSlider.setRange (-sliderRangeLimit, sliderRangeLimit, 0.001);
    valueSlider.setValue (constant.valueInput.constantValue.load(), juce::dontSendNotification);
    valueSlider.onValueChange = [this]
    {
        constant.valueInput.constantValue = (float) valueSlider.getValue();
    };
    addAndMakeVisible (valueSlider);

    updateSize();
}

int ConstantNodeComponent::getExtraContentHeight() const
{
    return 8 + sliderRowHeight + 6;
}

void ConstantNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);
    valueSlider.setBounds (area.removeFromTop (sliderRowHeight));
}

} // namespace gallium::editor
