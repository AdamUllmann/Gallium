#pragma once

#include "NodeComponent.h"
#include "MacroLinkableSlider.h"
#include "../Nodes/RangeNode.h"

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

    juce::ToggleButton logToggle;
    MacroLinkableSlider minSlider;
    MacroLinkableSlider maxSlider;
    MacroLinkableSlider midSlider; // only shown/laid out, and only counted as a visible port, while logToggle is checked
};

} // namespace gallium::editor
