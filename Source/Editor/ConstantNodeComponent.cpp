#include "ConstantNodeComponent.h"

namespace gallium::editor
{

ConstantNodeComponent::ConstantNodeComponent (gallium::ConstantNode& constantNode, MacroLinkController& linkController)
    : NodeComponent (constantNode), constant (constantNode), valueSlider (constant.valueInput, linkController)
{
    // Anything outside this is still perfectly usable via text mode, which
    // stores an ordinary unclamped JSON number with no range restriction at all.
    const double value = constant.valueInput.constantValue.load();
    valueSlider.setGrowing (100000.0);
    valueSlider.makeRoomFor (value);
    valueSlider.setValue (value, juce::dontSendNotification);
    valueSlider.setTooltip ("Type any number, or drag it: the knob's range grows to fit it");
    valueSlider.onValueChange = [this] { constant.valueInput.constantValue = (float) valueSlider.getValue(); };
    addKnob (valueSlider);

    updateSize();
}

int ConstantNodeComponent::getExtraContentHeight() const
{
    return settingHeight + 4;
}

void ConstantNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    const auto line = area.removeFromTop (settingHeight).translated (0, -4); // straight under Out
    nameLine (line, "Value");
    layoutSetting (valueSlider, line);
}

} // namespace gallium::editor
