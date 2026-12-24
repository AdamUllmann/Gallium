#pragma once

#include "MacroLinkableSlider.h"
#include "NodeComponent.h"
#include "SegmentedModeToggle.h"
#include "../Nodes/ShaperNode.h"

namespace gallium::editor
{

/**
    The Shaper's curve as it's set right now: what goes in across, from -1 to
    +1, what comes out up the side. The part the sound is reaching is lit, so
    it shows how far into the bend a sound is being pushed. Follows whatever
    drives Drive and Bias, like the Filter's curve.
*/
class ShaperDisplay : public juce::Component,
                      private juce::Timer
{
public:
    explicit ShaperDisplay (gallium::ShaperNode& node);
    ~ShaperDisplay() override;
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;

    gallium::ShaperNode& shaper;
    struct State { gallium::ShaperNode::Curve curve {}; float drive = 0.0f, bias = 0.0f, reach = 0.0f; };
    State read() const;
    State shown;
};

/** The Shaper node: its curve, Drive and Bias, and the display above. */
class ShaperNodeComponent : public NodeComponent
{
public:
    ShaperNodeComponent (gallium::ShaperNode& shaperNode, MacroLinkController& linkController);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    gallium::ShaperNode& shaper;
    SegmentedModeToggle curveToggle { "Soft", "Tube", "Hard", "Fold" };
    MacroLinkableSlider driveSlider, biasSlider;
    ShaperDisplay display;
};

} // namespace gallium::editor
