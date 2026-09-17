#pragma once

#include "NodeComponent.h"
#include "MacroLinkableSlider.h"
#include "../Nodes/FeedbackNode.h"

namespace gallium::editor
{

/** Inline Time/Feedback controls, live on the Feedback node itself -- both sliders are always macro-linkable, the same as Filter's Cutoff/Resonance (neither has a BPM-style alternate meaning that would need gating). */
class FeedbackNodeComponent : public NodeComponent
{
public:
    FeedbackNodeComponent (gallium::FeedbackNode& feedbackNode, MacroLinkController& linkController);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    gallium::FeedbackNode& feedback;

    MacroLinkableSlider timeSlider;
    MacroLinkableSlider feedbackSlider;
};

} // namespace gallium::editor
