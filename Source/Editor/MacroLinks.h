#pragma once

#include <JuceHeader.h>
#include "MacroLinkController.h"
#include "../Graph/Node.h"

namespace gallium::editor::macrolinks
{

/*
    Putting an input under a macro with the mouse, wherever the input is
    shown: its socket (NodeComponent), the number box beside some sockets
    (PortNumberBox), a slider (MacroLinkableSlider) or a Subgraph's knob.

    Either the macro's Link button is lit and the input is clicked, or the
    input is right-clicked and the macro chosen from the menu. Where the
    range doesn't show on the control itself, a small box with its two ends
    opens straight away.
*/

/** How an input's numbers read ("440 Hz", "50%") and how far they go. Plain
    numbers with no limits unless a slider says otherwise. */
struct NumberFormat
{
    std::function<juce::String (double)> toText;
    std::function<double (const juce::String&)> fromText;
    std::function<double (double)> limit;
};

/** An input, and where it's shown: `area` on `owner`, which is on the
    input's node, so while it's there the port and the format are too. */
struct Target
{
    juce::Component& owner;
    juce::Rectangle<int> area;
    gallium::InputPort& port;
    juce::Range<float> range;  // what the macro starts out with
    NumberFormat format {};
    bool opensRangeBox = true; // once it's linked. Not if the range shows on the control, or is always the same
    gallium::modulation::Travel travel {}; // of the slider
};

/** A knob a macro can take, for the number beside it, which is part of it. */
struct Taker
{
    virtual ~Taker() = default;

    /** Whether a click on it would put it under a macro whose Link button is lit. */
    virtual bool isBeingLinked() const = 0;

    /** Shows the range its macro has it over, if there's a box for that. True if it's under one, when there's no number to type. */
    virtual bool showRange() = 0;
};

/** Whether a macro could drive this input as things are: it takes a value, and no cable is in it. */
bool canLink (const gallium::InputPort& port);

/** As far below the number the input has as above it, so that a macro in
    the middle leaves it where it was: 0 to 2 for a 1, -1 to 1 for a 0. */
juce::Range<float> rangeAround (const gallium::InputPort& port);

/** Puts the input under the macro. One that has a macro already keeps its range. */
void link (gallium::InputPort& port, gallium::Macro& macro, juce::Range<float> range);

/** The two ends of the macro's range, to type or drag, in a small box pointing at the input. */
void showRangeBox (const Target& target);

/** The menu for right-clicking an input: something to move it, or which macro turns it and over what range. */
void showMenu (const Target& target, MacroLinkController& controller);

} // namespace gallium::editor::macrolinks
