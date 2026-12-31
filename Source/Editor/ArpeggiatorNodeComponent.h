#pragma once

#include "MacroLinkableSlider.h"
#include "NodeComponent.h"
#include "CountBox.h"
#include "../Nodes/ArpeggiatorNode.h"

#include <array>
#include <functional>

namespace gallium::editor
{

/**
    An Arpeggiator's steps, left to right, and what each one plays: a row is
    a note of the chord held, the lowest at the bottom, named while one is
    held. The bars underneath are the steps' velocities.

    Draw on it:
      - drag across the steps to draw. Along a row it's one long note; onto
        another row starts a new one (with Shift, every step is a new one);
      - click a note to take it out; drag it to make it longer or shorter,
        or to move it to another row;
      - right-drag to rub notes out;
      - drag across the bars to set velocities. At the bottom, a step is a
        rest. Double-click one for full.

    With a ready-made shape (Up, Down...) it shows what that plays, for the
    chord held or else for one of three notes. Drawing on it turns what's
    shown into a pattern, to carry on from.
*/
class ArpPatternView : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit ArpPatternView (gallium::ArpeggiatorNode& node);
    ~ArpPatternView() override;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    /** Turns the shape shown into a drawn pattern that plays the same. */
    void startPatternFromShape();

    std::function<void()> onShapeChanged;

    static constexpr int preferredHeight = 154;

private:
    static constexpr int maxSteps = gallium::ArpeggiatorNode::maxSteps, numRows = gallium::ArpeggiatorNode::numRows;
    using Pattern = std::array<std::array<int, numRows>, maxSteps>; // a note's length in steps, or 0

    struct Cell { int step = -1, row = -1; bool isValid() const { return step >= 0 && row >= 0; } };

    void timerCallback() override;
    juce::uint64 shownState() const;

    juce::Rectangle<float> rowsArea() const;
    juce::Rectangle<float> velocityArea() const;
    float stepWidth() const;
    Cell cellAt (juce::Point<float>, bool clampToGrid = false) const;

    Pattern readPattern() const;
    void writePattern (const Pattern&);

    /** What to draw: the pattern, or a preview of the shape. Rows past the top are given as numRows. */
    Pattern shownPattern (std::array<bool, maxSteps>& aboveTheTop) const;

    /** The step a note covering this cell starts on, or -1. */
    static int noteCovering (const Pattern&, Cell);
    static void putNote (Pattern&, int step, int row, int length);

    /** Density as it is now, for showing which steps it leaves out. */
    double densityNow() const;

    void drawTo (Cell);
    void setVelocitiesTo (juce::Point<float>);

    gallium::ArpeggiatorNode& arp;
    juce::uint64 lastState = 0;
    Cell hovered;

    enum class Gesture { none, draw, adjust, erase, velocity };
    Gesture gesture = Gesture::none;
    Pattern before {};              // as it was when the mouse went down
    Cell pressed, last;
    int grabbedStep = 0, grabbedLength = 0;
    bool moved = false, everyStep = false;
    std::array<int, maxSteps> drawnRow {}; // this drag's line, a row for each step
    juce::Point<float> lastVelocityPos;
};

/**
    An Arpeggiator node: the pattern, with the shape it starts from and how
    many steps it has; and Rate (as a note length, with the same 4/4, Trip
    and Dot choices as the other tempo-synced nodes), Gate, Swing, Octaves
    and Density, which can all be driven by a cable or a macro.
*/
class ArpeggiatorNodeComponent : public NodeComponent
{
public:
    ArpeggiatorNodeComponent (gallium::ArpeggiatorNode& arpNode, MacroLinkController& linkController);

    void paint (juce::Graphics& g) override;

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;
    int getVisibleOutputCount() const override;

private:
    void showShape();
    void updateRateRange();
    double nearestStepRate (double rate) const;
    void rateChanged();
    void updateValuesToggle();

    gallium::ArpeggiatorNode& arp;

    juce::ComboBox shapeBox;
    juce::TextButton clearButton { "Clear" };
    CountBox stepsBox { [this] { return arp.getSteps(); }, [this] (int steps) { arp.setSteps (steps); pattern.repaint(); }, 1, gallium::ArpeggiatorNode::maxSteps };
    juce::ToggleButton valuesToggle { "Show values" };

    ArpPatternView pattern;

    MacroLinkableSlider rateSlider, gateSlider, swingSlider, octavesSlider, densitySlider;
    juce::TextButton syncStraightButton { "4/4" }, syncTripletButton { "Trip" }, syncDottedButton { "Dot" };
    juce::ToggleButton restartToggle { "Restart on new chord" };

    juce::Rectangle<int> stepsArea; // its name
    double typedRate = -100.0;      // a length just typed into the box, kept as it is
    bool valueWired = false;        // an output other than MIDI feeds something, so they're all shown
    juce::TimedCallback watch { [this] { updateValuesToggle(); } };
};

} // namespace gallium::editor
