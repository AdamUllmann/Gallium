#pragma once

#include "NodeComponent.h"
#include "SegmentedModeToggle.h"
#include "MacroLinkableSlider.h"
#include "FilterResponseGraph.h"
#include "../Nodes/FilterNode.h"

namespace gallium::editor
{

/**
    Inline type selector (Lowpass/Highpass/Bandpass), Cutoff/Resonance
    sliders, a Slope knob, and a live frequency-response graph, all on the
    Filter node itself.

    Cutoff and Resonance are both ordinary InputPorts, same as any other
    modulatable input in Gallium, and both sliders here are
    MacroLinkableSlider rather than a plain juce::Slider -- see that
    class's own comment for the full mechanism (drag to claim an armed
    macro, drag the resulting range bar's own edges to adjust it, right-
    click to unassign). That single class also owns disabling either
    slider while its own input is a connection or MIDI source, so this
    component no longer needs its own polling Timer for that the way it
    used to.

    Slope is deliberately *not* an InputPort (see FilterNode.h for the
    full reasoning) -- slopeKnob is a plain, non-macro-linkable
    juce::Slider in rotary style, the same rotary look Macro's own value
    knob uses (MacroToolbar.cpp), stepped to exactly its four valid
    settings (6/12/18/24 dB/octave) via a discrete range plus
    textFromValueFunction, the same "labelled discrete step" pattern
    Oscillator's/Delay's own BPM-mode sliders already use, just rotary
    rather than linear here specifically because it isn't a modulatable
    InputPort the way those are.
*/
class FilterNodeComponent : public NodeComponent
{
public:
    FilterNodeComponent (gallium::FilterNode& filterNode, MacroLinkController& linkController);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    gallium::FilterNode& filter;

    SegmentedModeToggle typeToggle { "LP", "HP", "BP" };
    MacroLinkableSlider cutoffSlider;
    MacroLinkableSlider resonanceSlider;
    juce::Slider slopeKnob;
    FilterResponseGraph responseGraph;
};

} // namespace gallium::editor
