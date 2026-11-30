#include "FeedbackNodeComponent.h"

namespace gallium::editor
{

FeedbackNodeComponent::FeedbackNodeComponent (gallium::FeedbackNode& feedbackNode, MacroLinkController& linkController)
    : NodeComponent (feedbackNode), feedback (feedbackNode),
      timeSlider (feedback.timeInput, linkController),
      feedbackSlider (feedback.feedbackInput, linkController)
{
    timeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    timeSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    setSliderCaption (timeSlider, "Time");
    timeSlider.setRange (1.0, (double) gallium::FeedbackNode::maxDelayMs, 0.1);
    timeSlider.setSkewFactorFromMidPoint (300.0);
    timeSlider.setTextValueSuffix (" ms");
    timeSlider.setValue (feedback.timeInput.constantValue.load(), juce::dontSendNotification);
    timeSlider.onValueChange = [this] { feedback.timeInput.constantValue = (float) timeSlider.getValue(); };
    addAndMakeVisible (timeSlider);

    feedbackSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    feedbackSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    setSliderCaption (feedbackSlider, "Feedback");
    feedbackSlider.setRange (-(double) gallium::FeedbackNode::maxFeedback, (double) gallium::FeedbackNode::maxFeedback, 0.001);
    feedbackSlider.setValue (feedback.feedbackInput.constantValue.load(), juce::dontSendNotification);
    feedbackSlider.onValueChange = [this] { feedback.feedbackInput.constantValue = (float) feedbackSlider.getValue(); };
    addAndMakeVisible (feedbackSlider);

    updateSize();
}

int FeedbackNodeComponent::getExtraContentHeight() const
{
    return 8 + sliderRowHeight + 6   // time slider
            + sliderRowHeight + 6;    // feedback slider
}

void FeedbackNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);

    timeSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);

    feedbackSlider.setBounds (area.removeFromTop (sliderRowHeight));
}

} // namespace gallium::editor
