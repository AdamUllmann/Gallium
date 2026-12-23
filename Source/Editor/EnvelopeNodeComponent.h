#pragma once

#include "NodeComponent.h"
#include "MacroLinkableSlider.h"
#include "../Nodes/EnvelopeNode.h"

namespace gallium::editor
{

/**
    An Envelope node's shape, drawn to scale and edited by dragging, like
    Serum's envelope:
      - the peak point sets Attack (left/right);
      - the next point sets Decay (left/right) and Sustain (up/down);
      - the end point sets Release (left/right);
      - the small handle halfway along each stage bends its curve (up/down).
    Shift-drag for fine steps; double-click a point or handle to set it
    back to its default. A point whose value comes from a cable or a macro
    can't be dragged (it's drawn dimmed).

    Time runs left to right on one scale -- the grid is labelled -- so each
    point sits at its real time: the peak at Attack, the sustain point at
    Attack + Decay, the end at Attack + Decay + Release (the time held at
    Sustain isn't drawn; it lasts as long as the note). The scale fits
    itself to the envelope whenever you aren't dragging. A dot rides
    along the curve while it plays.

    Clicks anywhere else on it go to the node, so dragging there moves the
    node as usual.
*/
class EnvelopeDisplay : public juce::Component, private juce::Timer
{
public:
    EnvelopeDisplay (gallium::EnvelopeNode& node, juce::Slider& attack, juce::Slider& decay,
                     juce::Slider& sustain, juce::Slider& release);
    ~EnvelopeDisplay() override;

    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    enum class Handle { none, attack, decay, release, attackCurve, decayCurve, releaseCurve };

    void timerCallback() override;

    juce::Rectangle<float> plotArea() const;
    float xForMs (double ms) const;
    float yForLevel (float level) const;

    /** The curve's corner points: start, peak, sustain, end. */
    std::array<juce::Point<float>, 4> cornerPoints() const;

    /** A point on a stage's curve (stage 0 attack, 1 decay, 2 release), `p` 0 - 1 along it. */
    juce::Point<float> pointOnStage (int stage, float p) const;

    juce::Point<float> handlePosition (Handle) const;
    Handle handleAt (juce::Point<float>) const;
    bool isEditable (Handle) const;
    juce::String describe (Handle) const;

    /** A time scale that fits the envelope, ending on a round number. */
    void fitView();

    float curveFor (Handle) const;
    void setCurve (Handle, float value);

    gallium::EnvelopeNode& envelope;
    juce::Slider& attackSlider;
    juce::Slider& decaySlider;
    juce::Slider& sustainSlider;
    juce::Slider& releaseSlider;

    double viewMs = 1000.0;
    Handle hovered = Handle::none, dragging = Handle::none;
    double dragStartA = 0.0, dragStartD = 0.0, dragStartS = 0.0, dragStartR = 0.0;
    float dragStartCurve = 0.0f;
    juce::Point<float> grabOffset; // handle position minus where the mouse went down on it
    bool wasFine = false;          // Shift held: small relative steps (from where it was when Shift went down)
    juce::Point<float> fineAnchor;

    // Last values drawn, to repaint only when something changes.
    std::array<double, 7> drawnSettings {};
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
    macrolinks::Target getMacroTarget (int inputIndex) override;

private:
    void setUpTimeSlider (MacroLinkableSlider& slider, gallium::InputPort& port, const juce::String& caption);

    /** Attack, Decay and Release: 0 to 2 s over most of the slider, each tenfold step taking the same travel, then 2 s to 20 s at the end. */
    static juce::NormalisableRange<double> timeSliderRange();

    gallium::EnvelopeNode& envelope;

    MacroLinkableSlider attackSlider, decaySlider, sustainSlider, releaseSlider;
    juce::ToggleButton restartToggle { "Restart on each note" };
    static constexpr int displayHeight = 120;
    EnvelopeDisplay display;
};

} // namespace gallium::editor
