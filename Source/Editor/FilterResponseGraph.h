#pragma once

#include <JuceHeader.h>
#include "../Nodes/FilterNode.h"

namespace gallium::editor
{

/**
    A small inline frequency-response curve, live on the Filter node
    itself -- shows the magnitude response (dB, log-scaled frequency axis
    from 20Hz to 20kHz) for the node's current Type/Slope/Cutoff/Resonance,
    so turning the Slope knob (or Cutoff/Resonance) is something you can
    *see* change, not just hear.

    Recomputed via FilterNode::computeMagnitudeResponseDb() -- the exact
    same DSP FilterNode::process() itself runs, not a separately-derived
    formula that could silently drift out of sync with it.

    Reads the *sliders'* own currently-displayed Cutoff/Resonance value,
    not the InputPort's constantValue directly -- MacroLinkableSlider
    already keeps its own displayed value live-tracking an attached macro
    (see its own class comment), so reading through the sliders reuses
    that instead of duplicating it, and this graph updates correctly while
    a macro is sweeping either parameter. When Cutoff/Resonance is instead
    a connection or MIDI source, this shows the same last-known value the
    (disabled) slider itself is still displaying -- an approximation, not
    a live per-sample view of a modulated signal, the same honest
    limitation the slider itself already has.

    Polled on a Timer rather than driven by each control's own onChange,
    specifically so a live macro sweep updates this too (a macro moves the
    slider's displayed value via the slider's *own* timer, with
    dontSendNotification -- onChange never fires for that). The poll
    itself is cheap unless Type/Slope/Cutoff/Resonance has actually
    changed since the last tick (a handful of comparisons), so this costs
    nothing while the filter's settings are just sitting still.
*/
class FilterResponseGraph : public juce::Component,
                             private juce::Timer
{
public:
    FilterResponseGraph (gallium::FilterNode& filterNode,
                          juce::Slider& cutoffSliderToRead,
                          juce::Slider& resonanceSliderToRead);
    ~FilterResponseGraph() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    void rebuildPath();

    // Local ("screen") x for a given frequency, log-scaled across
    // [minFreqHz, maxFreqHz] -- linear-in-hz would spend almost the whole
    // width on the top octave or two and leave the low end unreadably
    // compressed, which is exactly backwards for a filter graph.
    static float frequencyToX (float hz, float width) noexcept;

    gallium::FilterNode& filter;
    juce::Slider& cutoffSlider;
    juce::Slider& resonanceSlider;

    juce::Path responsePath;

    // What responsePath was last actually built from -- timerCallback()
    // only rebuilds (and repaints) when one of these has changed since
    // the last tick. Cutoff/Resonance start at an impossible sentinel
    // (every real value is positive) so the very first tick always
    // rebuilds, regardless of what Type/Slope's own defaults happen to be.
    gallium::FilterNode::Type lastType { gallium::FilterNode::Type::lowPass };
    gallium::FilterNode::Slope lastSlope { gallium::FilterNode::Slope::db12 };
    float lastCutoff = -1.0f;
    float lastResonance = -1.0f;

    static constexpr float minDb = -48.0f;
    static constexpr float maxDb = 24.0f;
    static constexpr float minFreqHz = 20.0f;
    static constexpr float maxFreqHz = 20000.0f;
    static constexpr int numPoints = 40;
};

} // namespace gallium::editor
