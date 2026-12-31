#pragma once

#include "NodeComponent.h"
#include "UnitBox.h"
#include "MacroLinkableSlider.h"
#include "../Nodes/DelayNode.h"
#include "../Graph/TempoSync.h"

#include <vector>

namespace gallium::editor
{

/**
    Inline delay-time control, live on the Delay node itself, in ms, BPM or
    samples -- plus, when BPM is selected, a "Live tempo" checkbox and the
    same three independent tempo-sync family toggles ("4/4" / "Trip" /
    "Dot") OscillatorNodeComponent uses. See
    DelayNode.h for what BPM mode actually does, and specifically what
    the "Live tempo" toggle changes about it.

    In BPM mode, timeSlider stops being a continuous ms control and
    becomes a discrete step control instead, exactly as
    OscillatorNodeComponent's freqSlider does in its own BPM mode -- see
    that class's own doc comment for the mechanism (integer step index,
    textFromValueFunction, a live-tracking Timer).

    timeSlider is a MacroLinkableSlider, but macro-linking is only ever
    *allowed* in ms or Samples mode, never BPM -- for the same reason
    OscillatorNodeComponent's freqSlider restricts itself to Hz: BPM mode
    repurposes the slider to show a discrete step index, which a macro
    range captured from would be meaningless to DelayNode::process()
    (verified against its own source: it always interprets a resolved
    Time value as milliseconds for its search-based BPM-mode snapping,
    regardless of what produced it). ms and Samples are both otherwise
    fine to macro-link, but switching *between* them still force-detaches
    any existing attachment (see applyTimeModeToSlider()'s own comment) --
    the two use genuinely different units (milliseconds vs. raw sample
    count), so a range captured in one would be just as meaningless
    reinterpreted in the other.
*/
class DelayNodeComponent : public NodeComponent,
                            private juce::Timer
{
public:
    DelayNodeComponent (gallium::DelayNode& delayNode, MacroLinkController& linkController);
    ~DelayNodeComponent() override;

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    void timerCallback() override;

    void applyTimeModeToSlider();
    void applySliderValueToNode();

    // deriveAnchorFromConstantValue: true when (re-)entering BPM mode --
    // derive a fresh anchor from whatever ms value is currently in the
    // input. false when just reacting to a sync family toggle change
    // while already in BPM mode -- re-snap the *existing* anchor to
    // whichever available step is now nearest it, rather than re-deriving
    // from the input (which the direct anchored computation, see
    // DelayNode.h, doesn't keep updated once an anchor is set).
    void rebuildSteps (bool deriveAnchorFromConstantValue);

    gallium::DelayNode& delay;

    UnitBox timeUnit { { { "ms", "ms", "milliseconds" }, { "BPM", "BPM", "note lengths" }, { "smp", "Samples", "of the sound" } } };
    MacroLinkableSlider timeSlider;

    // Only shown/laid out in BPM.
    juce::ToggleButton followLiveTempoToggle;
    juce::TextButton syncStraightButton { "4/4" };
    juce::TextButton syncTripletButton { "Trip" };
    juce::TextButton syncDottedButton { "Dot" };

    // The current sorted, labeled step list timeSlider walks through in
    // BPM mode -- rebuilt whenever which sync families are enabled
    // changes. Empty in ms/Samples mode (unused there).
    std::vector<gallium::TempoSync::Step> currentSteps;
    double typedLength = 0.0; // a length just typed into the box, until the slider has taken it in
};

} // namespace gallium::editor
