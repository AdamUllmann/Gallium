#include "FilterNodeComponent.h"

namespace gallium::editor
{

FilterNodeComponent::FilterNodeComponent (gallium::FilterNode& filterNode, MacroLinkController& linkController)
    : NodeComponent (filterNode), filter (filterNode),
      cutoffSlider (filter.cutoffInput, linkController),
      resonanceSlider (filter.resonanceInput, linkController),
      responseGraph (filter, cutoffSlider, resonanceSlider)
{
    typeToggle.setSelectedIndex ((int) filter.getType());
    typeToggle.onChange = [this] (int newIndex)
    {
        filter.setType (static_cast<gallium::FilterNode::Type> (newIndex));
    };
    addAndMakeVisible (typeToggle);

    cutoffSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    cutoffSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    setSliderCaption (cutoffSlider, "Cutoff");
    cutoffSlider.setRange ((double) gallium::FilterNode::minCutoffHz, (double) gallium::FilterNode::maxCutoffHz, 0.01);
    cutoffSlider.setSkewFactorFromMidPoint (1000.0);
    cutoffSlider.setTextValueSuffix (" Hz");
    cutoffSlider.setValue (filter.cutoffInput.constantValue.load(), juce::dontSendNotification);
    cutoffSlider.onValueChange = [this] { filter.cutoffInput.constantValue = (float) cutoffSlider.getValue(); };
    addAndMakeVisible (cutoffSlider);

    resonanceSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    resonanceSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    setSliderCaption (resonanceSlider, "Res");
    resonanceSlider.setRange ((double) gallium::FilterNode::minResonance, (double) gallium::FilterNode::maxResonance, 0.001);
    resonanceSlider.setSkewFactorFromMidPoint (1.0);
    resonanceSlider.setTextValueSuffix (" Q");
    resonanceSlider.setValue (filter.resonanceInput.constantValue.load(), juce::dontSendNotification);
    resonanceSlider.onValueChange = [this] { filter.resonanceInput.constantValue = (float) resonanceSlider.getValue(); };
    addAndMakeVisible (resonanceSlider);

    // Not an InputPort (see FilterNode.h), so a plain drop-down of its
    // four settings. Item ids are the Slope enum's values plus one.
    slopeBox.addItemList ({ "6 dB", "12 dB", "18 dB", "24 dB" }, 1);
    slopeBox.setSelectedId ((int) filter.getSlope() + 1, juce::dontSendNotification);
    slopeBox.setTooltip ("Slope: how steeply the filter cuts off, in dB per octave");
    slopeBox.getProperties().set ("fontSize", 12.5f);
    slopeBox.onChange = [this]
    {
        if (const int id = slopeBox.getSelectedId(); id > 0)
            filter.setSlope (static_cast<gallium::FilterNode::Slope> (id - 1));
    };
    addAndMakeVisible (slopeBox);

    addAndMakeVisible (responseGraph);

    updateSize();
}

int FilterNodeComponent::getExtraContentHeight() const
{
    return 8 + 22 + 6             // type toggle and slope drop-down
            + sliderRowHeight + 6 // cutoff slider
            + sliderRowHeight + 6 // resonance slider
            + 54;                 // response graph
}

void FilterNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);

    auto typeRow = area.removeFromTop (22);
    slopeBox.setBounds (typeRow.removeFromRight (72));
    typeRow.removeFromRight (6);
    typeToggle.setBounds (typeRow);
    area.removeFromTop (6);

    cutoffSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);

    resonanceSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);

    responseGraph.setBounds (area.removeFromTop (54));
}

} // namespace gallium::editor
