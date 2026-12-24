#pragma once

#include <JuceHeader.h>
#include "../Nodes/FilterNode.h"

namespace gallium::editor
{

class MacroLinkableSlider;

/**
    The Filter node's curve: how loud each frequency from 20 Hz to 20 kHz
    comes out, with the Type, Slope, Cutoff and Resonance the filter is
    using right now -- so it moves with whatever moves them, a slider, a
    macro, or an envelope or LFO through a cable (InputPort::getShown()).
    In a voice box that's the newest note's.

    The curve is worked out, not measured, by FilterNode::getResponseDb().

    A cutoff or resonance driven faster than the eye can follow (by an
    audio-rate oscillator) has no one curve: it shows the range it sweeps
    as a band, and the average across it as the line.

    The dot at the cutoff is a handle: drag it sideways for Cutoff and up or
    down for Resonance, with Shift for fine steps; double-click to reset
    both. It moves the sliders, so a macro on one of them has its range
    moved, and one with a cable in it stays put.
*/
class FilterResponseGraph : public juce::Component,
                            private juce::Timer
{
public:
    FilterResponseGraph (gallium::FilterNode& filterNode, MacroLinkableSlider& cutoff, MacroLinkableSlider& resonance);
    ~FilterResponseGraph() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    /** Only the handle takes the mouse: anywhere else, a click goes to the node underneath. */
    bool hitTest (int x, int y) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void rebuild();
    bool canDrag() const;

    float xFor (float hz) const noexcept;
    float hzAt (float x) const noexcept;
    float yFor (float db) const noexcept;
    float responseDb (float cutoff, float resonance, float hz) const noexcept;

    gallium::FilterNode& filter;
    MacroLinkableSlider& cutoffSlider;
    MacroLinkableSlider& resonanceSlider;

    /** What the curve was drawn from. */
    struct State
    {
        gallium::FilterNode::Type type {};
        gallium::FilterNode::Slope slope {};
        gallium::InputPort::Shown cutoff, resonance;
        double sampleRate = 0.0;
    };
    State read() const;
    bool looksDifferent (const State& a, const State& b) const;

    State shown;
    juce::Path curve, band;       // band: empty unless something moves too fast to follow
    juce::Point<float> handle;

    int stillTicks = 0;
    bool hovered = false, dragging = false;
    juce::Point<float> dragAnchor, dragValue; // the mouse, and where the handle was: x in pixels, y as the resonance slider's 0..1
    bool dragWasFine = false;

    static constexpr float minDb = -48.0f, maxDb = 30.0f; // Resonance reaches +26
    static constexpr float minHz = 20.0f, maxHz = 20000.0f;
    static constexpr int movingHz = 60, stillHz = 20;
};

} // namespace gallium::editor
