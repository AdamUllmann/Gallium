#pragma once

#include "NodeComponent.h"
#include "UnitBox.h"
#include "MacroLinkableSlider.h"
#include "../Nodes/RandomNode.h"
#include "../Graph/TempoSync.h"

#include <functional>
#include <vector>

namespace gallium::editor
{

/**
    A small display of what Time, Smooth and the glide shape do: a fixed
    run of random steps, drawn with the node's current settings.

    Time sets how close together the steps are -- not to scale (a
    20 kHz random drawn to scale would be a solid smear), but on a log
    scale from 2 steps across at 0.1 Hz (one value every 10 s) to 24 at
    20 kHz and faster, so a faster random always looks faster. Around
    45 Hz it shows about 7.
*/
class RandomPreview : public juce::Component, private juce::Timer
{
public:
    /** stepMs: how long each value lasts now, in ms (the editor works it out from Time and its unit). */
    RandomPreview (gallium::RandomNode& node, std::function<double()> stepMs);

    /** How many steps fit across the preview for a step of `ms`. */
    static float stepsAcross (double ms) noexcept;
    ~RandomPreview() override;

    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    float smoothShown() const;

    gallium::RandomNode& random;
    std::function<double()> stepMs;
    float shownSmooth = -1.0f, shownSteps = -1.0f;
    int shownShape = -1;
};

/**
    The Random node's controls:
      - Time, in Samples / ms / Hz / BPM, with the same 4/4 / Trip / Dot step
        knob Delay has in BPM mode (see DelayNodeComponent.h for how
        that works). Switching unit keeps the same speed -- 1
        sample becomes 0.02 ms at 48 kHz, 250 ms becomes the nearest
        note length -- rather than reading the old number in the new
        unit.
      - Smooth, 0-100%.
      - The glide shape, as a drop-down over a preview of the result.

    Time can be macro-linked in Samples, ms or Hz, not BPM (where the slider
    shows a step index, as Delay's does); changing unit detaches it.
*/
class RandomNodeComponent : public NodeComponent,
                             private juce::Timer
{
public:
    RandomNodeComponent (gallium::RandomNode& randomNode, MacroLinkController& linkController);
    ~RandomNodeComponent() override;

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

    UnitBox timeUnit { { { "smp", "Samples", "of the sound" }, { "ms", "ms", "milliseconds" }, { "Hz", "Hz", "times a second" }, { "BPM", "BPM", "note lengths" } } };
    MacroLinkableSlider timeSlider;
    juce::TextButton syncStraightButton { "4/4" };
    juce::TextButton syncTripletButton { "Trip" };
    juce::TextButton syncDottedButton { "Dot" };
    MacroLinkableSlider smoothSlider;
    juce::ComboBox glideBox;
    RandomPreview preview;
    static constexpr int previewHeight = 40;

    std::vector<gallium::TempoSync::Step> currentSteps;
    double typedLength = 0.0; // a length just typed into the box, until the slider has taken it in
};

} // namespace gallium::editor
