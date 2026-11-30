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

    // Not an InputPort, so a plain juce::Slider, not a MacroLinkableSlider
    // -- see this class's and FilterNode's own comments for why. Rotary,
    // matching Macro's own value knob (MacroToolbar.cpp) -- the one other
    // rotary control already in this codebase -- specifically because
    // this is the first *node-level* control that isn't a continuous
    // InputPort, and a knob reads as "a setting", visually distinct from
    // the linear sliders above it that all represent a modulatable signal.
    slopeKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slopeKnob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 18);
    setSliderCaption (slopeKnob, "Slope");
    slopeKnob.setRange (0.0, 3.0, 1.0); // four discrete steps: db6/db12/db18/db24
    slopeKnob.textFromValueFunction = [] (double v) -> juce::String
    {
        switch ((int) v)
        {
            case 0:  return "6 dB";
            case 1:  return "12 dB";
            case 2:  return "18 dB";
            default: return "24 dB";
        }
    };
    slopeKnob.valueFromTextFunction = [] (const juce::String& text) -> double
    {
        const auto t = text.trim();
        if (t.startsWith ("6"))  return 0.0;
        if (t.startsWith ("12")) return 1.0;
        if (t.startsWith ("18")) return 2.0;
        if (t.startsWith ("24")) return 3.0;
        return 1.0; // unrecognised typed text -- fall back to the default (db12) rather than reject it
    };
    slopeKnob.setValue ((double) (int) filter.getSlope(), juce::dontSendNotification);
    slopeKnob.onValueChange = [this]
    {
        filter.setSlope (static_cast<gallium::FilterNode::Slope> ((int) slopeKnob.getValue()));
    };
    addAndMakeVisible (slopeKnob);

    addAndMakeVisible (responseGraph);

    updateSize();
}

int FilterNodeComponent::getExtraContentHeight() const
{
    return 8 + 22 + 6    // type toggle
            + sliderRowHeight + 6 // cutoff slider
            + sliderRowHeight + 6 // resonance slider
            + 64 + sliderCaptionHeight + 6 // slope knob (rotary, needs more vertical room than a linear slider)
            + 54;         // response graph
}

void FilterNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);

    typeToggle.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);

    cutoffSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);

    resonanceSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);

    // Knob sized to a modest square and left-aligned rather than
    // stretched across the full node width -- a rotary control stretched
    // to fill a wide rectangle just looks like a small knob adrift in
    // empty space, not a deliberate use of the width the way a linear
    // slider's text box does.
    auto knobRow = area.removeFromTop (64 + sliderCaptionHeight);
    slopeKnob.setBounds (knobRow.removeFromLeft (64));
    area.removeFromTop (6);

    responseGraph.setBounds (area.removeFromTop (54));
}

} // namespace gallium::editor
