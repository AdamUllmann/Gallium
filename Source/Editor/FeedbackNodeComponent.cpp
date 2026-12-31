#include "FeedbackNodeComponent.h"

namespace gallium::editor
{

FeedbackNodeComponent::FeedbackNodeComponent (gallium::FeedbackNode& feedbackNode, MacroLinkController& linkController)
    : NodeComponent (feedbackNode), feedback (feedbackNode),
      timeSlider (feedback.timeInput, linkController),
      feedbackSlider (feedback.feedbackInput, linkController)
{
    timeSlider.setRange (1.0, (double) gallium::FeedbackNode::maxDelayMs, 0.1);
    timeSlider.setSkewFactorFromMidPoint (300.0);
    timeSlider.setTextValueSuffix (" ms");
    timeSlider.setValue (feedback.timeInput.constantValue.load(), juce::dontSendNotification);
    timeSlider.onValueChange = [this] { feedback.timeInput.constantValue = (float) timeSlider.getValue(); };
    addSetting (timeSlider);

    feedbackSlider.setRange (-(double) gallium::FeedbackNode::maxFeedback, (double) gallium::FeedbackNode::maxFeedback, 0.001);
    feedbackSlider.setValue (feedback.feedbackInput.constantValue.load(), juce::dontSendNotification);
    feedbackSlider.onValueChange = [this] { feedback.feedbackInput.constantValue = (float) feedbackSlider.getValue(); };
    addSetting (feedbackSlider);

    updateSize();
}

int FeedbackNodeComponent::getExtraContentHeight() const
{
    return 4; // it's all beside the sockets
}

} // namespace gallium::editor
