#pragma once

#include "NodeComponent.h"
#include "MacroLinkableSlider.h"
#include "../Nodes/EnvelopeNode.h"

namespace gallium::editor
{

/**
    Draws an Envelope node's shape from its Attack, Decay, Sustain and
    Release sliders, with a dot riding along it while it plays. Each
    stage's width follows the square root of its time, so a short attack
    next to a long release still shows up; the sustain section is a fixed
    width, since it lasts as long as the note is held.
*/
class EnvelopeDisplay : public juce::Component, private juce::Timer
{
public:
    EnvelopeDisplay (gallium::EnvelopeNode& node, juce::Slider& attack, juce::Slider& decay,
                     juce::Slider& sustain, juce::Slider& release);
    ~EnvelopeDisplay() override;

    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;

    /** The curve's corner points: start, peak, sustain start, sustain end, end. */
    std::array<juce::Point<float>, 5> cornerPoints (juce::Rectangle<float> area) const;

    gallium::EnvelopeNode& envelope;
    juce::Slider& attackSlider;
    juce::Slider& decaySlider;
    juce::Slider& sustainSlider;
    juce::Slider& releaseSlider;

    // Last values drawn, to repaint only when something changes.
    std::array<double, 4> drawnSettings {};
    int drawnStage = -1;
    float drawnLevel = -1.0f, drawnProgress = -1.0f;
};

/**
    An Envelope node: the curve display and its Attack, Decay, Sustain and
    Release sliders (each macro-linkable, like every other node's). What
    starts it is wired up on the canvas: its MIDI socket, its Gate, or both.
*/
class EnvelopeNodeComponent : public NodeComponent
{
public:
    EnvelopeNodeComponent (gallium::EnvelopeNode& envelopeNode, MacroLinkController& linkController);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    void setUpTimeSlider (MacroLinkableSlider& slider, gallium::InputPort& port, const juce::String& caption);

    gallium::EnvelopeNode& envelope;

    MacroLinkableSlider attackSlider, decaySlider, sustainSlider, releaseSlider;
    juce::ToggleButton restartToggle { "Restart on each note" }; // EXPERIMENT
    EnvelopeDisplay display;
};

} // namespace gallium::editor
