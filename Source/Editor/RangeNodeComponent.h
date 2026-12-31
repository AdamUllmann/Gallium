#pragma once

#include "NodeComponent.h"
#include "MacroLinkableSlider.h"
#include "../Nodes/RangeNode.h"

#include <functional>

namespace gallium::editor
{

/**
    Inline Min/Max sliders plus a Log checkbox, live on the Range node
    itself. Checking Log reveals a third slider, Mid, and its own input
    port -- RangeNode always has all four input ports (see its own class
    comment for why the port itself is never actually added or removed),
    so what toggling Log really does here is call getVisibleInputCount()
    to hide/show the last one and, when hiding it, forcibly clear
    anything that happened to be wired into it (see logToggle's onClick)
    so NodeGraphCanvas never tries to draw a cable to a port that no
    longer has a reserved position in this component's own layout.

    Min, Max, and Mid are all ordinary InputPorts, same as Filter's
    Cutoff/Resonance, and all three sliders here are MacroLinkableSlider
    rather than a plain juce::Slider -- see that class's own comment for
    the full mechanism (drag to claim an armed macro, drag the resulting
    range bar's own edges to adjust it, right-click to unassign). That
    single class also owns disabling a slider while its own input is a
    connection or MIDI source, so this component no longer needs its own
    polling Timer for that the way it used to.
*/
/**
    The Range node's graph: Input (-1 to +1) across, the output up the
    side, from Min to Max -- a straight line, or in Log mode the curve
    through Mid. It sits in the empty space beside the Min/Max/Mid socket
    names and the Log box, so the node is no bigger for it.

    Min (the left end), Max (the right end) and, in Log mode, Mid (the
    centre) are handles: drag one up or down and the value follows the
    mouse; hold Shift for fine steps; double-click to reset it (Min 0, Max
    1, Mid halfway, which makes the curve straight). Mid stays between Min
    and Max. A handle whose input is wired (a cable, MIDI or a macro)
    shows the value it's getting and can't be dragged, like its slider.

    The view fits Min, Max and Mid with a little room, and refits when a
    drag ends rather than during it, so a handle stays under the mouse.
    A dot shows where the Input is right now, while the node is running.
*/
class RangeDisplay : public juce::Component, private juce::Timer
{
public:
    enum class Handle { none, min, max, mid };

    RangeDisplay (gallium::RangeNode& node, std::function<void (Handle, float)> setValue);
    ~RangeDisplay() override;

    void paint (juce::Graphics&) override;

    /** Only the handles take the mouse: anywhere else on the graph, a click
        goes to the node underneath (to drag the node, say). */
    bool hitTest (int x, int y) override;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    struct Values { float min, max, mid, input; bool live; };
    Values current() const;
    gallium::InputPort& portFor (Handle h) const;
    bool isEditable (Handle h) const;
    float valueOf (Handle h, const Values& v) const;

    juce::Rectangle<float> plotArea() const;
    float yFor (float value) const;
    float valueAtY (float y) const;
    juce::Point<float> handlePosition (Handle h, const Values& v) const;
    Handle handleAt (juce::Point<float> p) const;
    void fitView (const Values& v);
    void keepMidInside (float newMin, float newMax);
    void timerCallback() override;

    gallium::RangeNode& range;
    std::function<void (Handle, float)> setValue;

    float viewLo = 0.0f, viewHi = 1.0f;
    Handle hovered = Handle::none, dragging = Handle::none;
    float dragStartValue = 0.0f, dragStartY = 0.0f;
    juce::String lastShownState;
};

class RangeNodeComponent : public NodeComponent
{
public:
    RangeNodeComponent (gallium::RangeNode& rangeNode, MacroLinkController& linkController);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;
    int getVisibleInputCount() const override;

private:
    gallium::RangeNode& range;

    juce::ToggleButton logToggle, zeroToggle;
    MacroLinkableSlider minSlider;
    MacroLinkableSlider maxSlider;
    MacroLinkableSlider midSlider; // only shown/laid out, and only counted as a visible port, while logToggle is checked
    RangeDisplay display;
};

} // namespace gallium::editor
