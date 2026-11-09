#include "GraphIONodeComponents.h"

namespace gallium::editor
{

namespace
{
    void setUpCaption (juce::Label& label, const juce::String& text, juce::Component& parent)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (juce::Font (12.0f));
        label.setColour (juce::Label::textColourId, juce::Colours::grey);
        parent.addAndMakeVisible (label);
    }

    void setUpNameEditor (juce::TextEditor& editor, const juce::String& text, juce::Component& parent)
    {
        editor.setText (text, juce::dontSendNotification);
        editor.setFont (juce::Font (13.0f));
        editor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff1c1c22));
        editor.setSelectAllWhenFocused (true);
        parent.addAndMakeVisible (editor);
    }

    void setUpOrderSlider (juce::Slider& slider, int order, juce::Component& parent)
    {
        slider.setSliderStyle (juce::Slider::IncDecButtons);
        slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 40, 20);
        slider.setRange (0.0, 99.0, 1.0);
        slider.setValue ((double) order, juce::dontSendNotification);
        slider.setTooltip ("Where this socket sits on the Subgraph node -- lower numbers first");
        parent.addAndMakeVisible (slider);
    }

    constexpr int controlRowHeight = 22;
    constexpr int captionWidth = 54;
}

GraphInputNodeComponent::GraphInputNodeComponent (gallium::GraphInputNode& nodeToShow)
    : NodeComponent (nodeToShow), input (nodeToShow)
{
    setUpCaption (nameCaption, "Name", *this);
    setUpCaption (defaultCaption, "Default", *this);
    setUpCaption (orderCaption, "Order", *this);

    setUpNameEditor (nameEditor, input.portName, *this);
    nameEditor.setTooltip ("The socket's name on the Subgraph node");
    nameEditor.onTextChange = [this] { input.portName = nameEditor.getText(); };

    defaultSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    defaultSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    defaultSlider.setRange (-1000.0, 1000.0, 0.001); // a wide range -- type an exact value into the box for anything fine-grained
    defaultSlider.setValue ((double) input.defaultValue.load(), juce::dontSendNotification);
    defaultSlider.setTooltip ("Output when nothing feeds this input, and the starting value of the socket on a newly placed Subgraph node");
    defaultSlider.onValueChange = [this] { input.defaultValue = (float) defaultSlider.getValue(); };
    addAndMakeVisible (defaultSlider);

    setUpOrderSlider (orderSlider, input.order, *this);
    orderSlider.onValueChange = [this] { input.order = (int) orderSlider.getValue(); };

    updateSize();
}

int GraphInputNodeComponent::getExtraContentHeight() const
{
    return 6 + 3 * (controlRowHeight + 4) + 4;
}

void GraphInputNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 4);

    auto row = area.removeFromTop (controlRowHeight);
    nameCaption.setBounds (row.removeFromLeft (captionWidth));
    nameEditor.setBounds (row);
    area.removeFromTop (4);

    row = area.removeFromTop (controlRowHeight);
    defaultCaption.setBounds (row.removeFromLeft (captionWidth));
    defaultSlider.setBounds (row);
    area.removeFromTop (4);

    row = area.removeFromTop (controlRowHeight);
    orderCaption.setBounds (row.removeFromLeft (captionWidth));
    orderSlider.setBounds (row.removeFromLeft (96));
}

GraphOutputNodeComponent::GraphOutputNodeComponent (gallium::GraphOutputNode& nodeToShow)
    : NodeComponent (nodeToShow), output (nodeToShow)
{
    setUpCaption (nameCaption, "Name", *this);
    setUpCaption (orderCaption, "Order", *this);

    setUpNameEditor (nameEditor, output.portName, *this);
    nameEditor.setTooltip ("The socket's name on the Subgraph node");
    nameEditor.onTextChange = [this] { output.portName = nameEditor.getText(); };

    setUpOrderSlider (orderSlider, output.order, *this);
    orderSlider.onValueChange = [this] { output.order = (int) orderSlider.getValue(); };

    updateSize();
}

int GraphOutputNodeComponent::getExtraContentHeight() const
{
    return 6 + 2 * (controlRowHeight + 4) + 4;
}

void GraphOutputNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 4);

    auto row = area.removeFromTop (controlRowHeight);
    nameCaption.setBounds (row.removeFromLeft (captionWidth));
    nameEditor.setBounds (row);
    area.removeFromTop (4);

    row = area.removeFromTop (controlRowHeight);
    orderCaption.setBounds (row.removeFromLeft (captionWidth));
    orderSlider.setBounds (row.removeFromLeft (96));
}

} // namespace gallium::editor
