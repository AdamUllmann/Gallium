#include "ConstantNodeComponent.h"
#include "ValueFormat.h"

namespace gallium::editor
{

namespace
{
    // The widest the on-node slider gets -- anything outside this is still
    // perfectly usable via text mode, which stores an ordinary unclamped
    // JSON number with no range restriction at all.
    constexpr double sliderRangeLimit = 100000.0;
}

ConstantNodeComponent::ConstantNodeComponent (gallium::ConstantNode& constantNode, MacroLinkController& linkController)
    : NodeComponent (constantNode), constant (constantNode), valueSlider (constant.valueInput, linkController)
{
    valueSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    valueSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 64, 20);
    setSliderCaption (valueSlider, "Value");
    const double value = constant.valueInput.constantValue.load();
    valueSlider.setRange (0.0, 1.0, 0.001);
    makeRoomFor (value);
    valueSlider.setValue (value, juce::dontSendNotification);
    valueSlider.valueFromTextFunction = [this] (const juce::String& text)
    {
        const double typed = valueformat::fromText (text, valueSlider.getTextValueSuffix());
        makeRoomFor (typed);
        return typed;
    };
    valueSlider.setTooltip ("Type any number: the slider's range grows to fit it");
    valueSlider.onValueChange = [this]
    {
        constant.valueInput.constantValue = (float) valueSlider.getValue();
    };
    addAndMakeVisible (valueSlider);

    timerCallback();
    startTimerHz (8);

    updateSize();
}

void ConstantNodeComponent::makeRoomFor (double value)
{
    const double largest = juce::jmax (std::abs (value), std::abs (valueSlider.getMinimum()), valueSlider.getMaximum());
    double limit = 1.0;
    while (limit < largest && limit < sliderRangeLimit)
        limit *= 10.0;

    const double lowest = value < 0.0 || valueSlider.getMinimum() < 0.0 ? -limit : 0.0;
    if (limit != valueSlider.getMaximum() || lowest != valueSlider.getMinimum())
        valueSlider.setRange (lowest, limit, 0.001);
}

void ConstantNodeComponent::timerCallback()
{
    // A macro's range can reach past the value it was linked at.
    if (constant.valueInput.mode.load() == gallium::InputSourceMode::macro)
    {
        makeRoomFor ((double) constant.valueInput.macroRangeMin.load());
        makeRoomFor ((double) constant.valueInput.macroRangeMax.load());
    }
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
