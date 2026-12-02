#pragma once

#include "NodeComponent.h"
#include "SegmentedModeToggle.h"
#include "MacroLinkableSlider.h"
#include "../Nodes/RandomNode.h"
#include "../Graph/TempoSync.h"

#include <vector>

namespace gallium::editor
{

/**
    A small display of what Smooth and the glide shape do: a fixed run of
    random steps, drawn with the node's current settings. It shows the
    shape of the output, not its speed (Time sets that).
*/
class RandomPreview : public juce::Component, private juce::Timer
{
public:
    explicit RandomPreview (gallium::RandomNode& node);
    ~RandomPreview() override;

    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    float smoothShown() const;

    gallium::RandomNode& random;
    float shownSmooth = -1.0f;
    int shownShape = -1;
};

/**
    The Random node's controls:
      - Time, in Samples / ms / Hz / BPM, with the same 4/4 / Trip / Dot step
        slider Delay uses in BPM mode (see DelayNodeComponent.h for how
        that slider works). Switching unit keeps the same speed -- 1
        sample becomes 0.02 ms at 48 kHz, 250 ms becomes the nearest
        note length -- rather than reading the old number in the new
        unit.
      - Smooth, 0-100%.
      - The glide shape, as a drop-down beside a preview of the result.

    Time can be macro-linked in Samples, ms or Hz, not BPM (where the slider
    shows a step index, as Delay's does); changing unit detaches it.
*/
class RandomNodeComponent : public NodeComponent,
                             private juce::Timer
{
public:
    RandomNodeComponent (gallium::RandomNode& randomNode, MacroLinkController& linkController);
    ~RandomNodeComponent() override;

    void paint (juce::Graphics&) override;

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    void timerCallback() override;

    // deriveFromTime: in BPM, pick the note length nearest Time (in ms)
    // rather than keeping the node's current one.
    void applyTimeModeToSlider (bool deriveFromTime);
    void applySliderValueToNode();
    void rebuildSteps (bool deriveFromConstantValue);
    double currentStepMs() const;

    gallium::RandomNode& random;

    SegmentedModeToggle timeModeToggle { "Samples", "ms", "Hz", "BPM" };
    MacroLinkableSlider timeSlider;
    juce::TextButton syncStraightButton { "4/4" };
    juce::TextButton syncTripletButton { "Trip" };
    juce::TextButton syncDottedButton { "Dot" };
    MacroLinkableSlider smoothSlider;
    juce::ComboBox glideBox;
    RandomPreview preview;
    juce::Rectangle<int> glideCaptionArea;

    std::vector<gallium::TempoSync::Step> currentSteps;
};

} // namespace gallium::editor
