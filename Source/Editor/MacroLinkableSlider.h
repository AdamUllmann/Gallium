#pragma once

#include <JuceHeader.h>
#include "MacroLinkController.h"
#include "MacroLinks.h"
#include "../Graph/Node.h"

#include <functional>

namespace gallium::editor
{

/**
    What sets one of a node's inputs by hand: on every node a knob, with its number
    in a box beside it (NodeComponent::addSetting()). The number can be typed,
    dragged like the knob, or right-clicked for the same menu.

    A juce::Slider that can be attached to a macro directly, Serum-style:
    while a macro is "armed" (see MacroLinkController), a click on this
    slider claims it, as on any other input (see MacroLinks.h).
    Once attached, a coloured bar overlaid on the slider's own track
    shows the range the macro will sweep this parameter across, with its
    two edges directly draggable to adjust that range at any time, and
    the slider's own displayed position tracks the macro's live output
    (via a polling Timer) rather than sitting still while the parameter
    it represents is actually moving somewhere else entirely.

    Once attached, dragging the slider's own body -- anywhere except the
    two range-handle edges -- moves the *whole* range together rather
    than resizing it: both macroRangeMin and macroRangeMax shift by the
    same amount, so the range's own width never changes, and the macro's
    own knob position keeps landing on exactly the value you drag to,
    relative to wherever the window ends up (see moveRangeToValueAtX()).
    This is how you reposition an already-configured sweep on the
    parameter's own scale -- slide the whole thing left or right --
    without touching how wide it is or where the macro currently happens
    to be pointing within it. The two range-handle edges remain a
    separate, independent gesture for changing the width itself; right-
    click offers the same menu as every other input: link it to a macro,
    type the range, unassign it. This same slider also owns its own enabled/disabled state for the connection/MIDI modes every
    InputPort already has -- consolidating what used to be a separate
    polling Timer on each owning node component into this one, since both
    needs read the same `mode` atomic at the same cadence anyway.

    As a knob it's the same, but for the range: that's an arc around it, set in the
    menu's box rather than by dragging its ends.

    port is a reference into whichever node this slider belongs to; it
    already outlives every one of that node's own child components,
    including this one, so no lifetime management is needed here beyond
    that of any other node-component member slider.

    setMacroLinkingAllowed()/forceDetach() exist for exactly one situation:
    a slider whose own numeric meaning changes depending on some other
    mode -- Oscillator's Frequency and Delay's Time, whose BPM mode
    repurposes the same slider to show a discrete step *index* rather than
    Hz/ms directly. A macro range captured from that index would be
    nonsense to the DSP, which always interprets a resolved value as
    Hz/ms regardless of what produced it (verified against both nodes'
    own process() before this was designed, not assumed) -- so the owning
    node component calls forceDetach() on every mode change, unconditionally,
    and setMacroLinkingAllowed(false) while in whichever mode(s) a slider's
    numeric meaning doesn't match "the DSP will read this as a mapped
    range in this slider's own units". A slider that never has this
    problem (Filter's Cutoff/Resonance, Range's Min/Max/Mid) never needs
    to call either -- both default to "always allowed", matching how
    those already behave.
*/
class MacroLinkableSlider : public juce::Slider,
                             public macrolinks::Taker,
                             private juce::Timer
{
public:
    MacroLinkableSlider (gallium::InputPort& portToControl, MacroLinkController& controller);
    ~MacroLinkableSlider() override;

    /** Gates whether an armed macro can be claimed by dragging this slider -- see this class's own comment for why a slider might need to say no sometimes. Doesn't itself detach an existing attachment; call forceDetach() for that. */
    void setMacroLinkingAllowed (bool allowed) noexcept { macroLinkingAllowed = allowed; }

    /** Whether this is the slider for `input`. */
    bool controls (const gallium::InputPort& input) const noexcept { return &input == &port; }

    /** Whether a macro could be linked now: not while a cable or MIDI sets the parameter, or while the slider can't show a range (see setMacroLinkingAllowed()). */
    bool canTakeMacro() const noexcept { return macroLinkingAllowed && ! overridden && canBeEdited(); }

    /** Whether a cable could move it, or does: not while it's showing something
        else, or while MIDI sets the parameter. */
    bool canBeMoved() const noexcept { return macroLinkingAllowed && ! overridden; }

    /** This input for the menu and the range box: they point at `area` on `owner`, the slider itself or its socket's node. */
    macrolinks::Target getMacroTarget (juce::Component& owner, juce::Rectangle<int> area);

    /** Takes the parameter off its macro, if it has one, at the value the macro gives it now. */
    void forceDetach();

    /** Something else sets this parameter (an Oscillator's frequency, while MIDI
        plays it), or nothing would come of setting it (its Detune, in BPM): greyed
        out, whatever its mode. `inItsPlace` goes in the box instead of a number
        nobody hears: "MIDI". */
    void setOverridden (bool isOverridden, const juce::String& inItsPlace = {});
    bool isOverridden() const noexcept { return overridden; }

    /** Its unit is on a button in the box (UnitBox), so the number goes without. */
    void setUnitOnButton (bool isOnButton);

    /** The unit `value` is written in ("Hz", "kHz", "s"), or nothing. */
    juce::String getUnitOf (double value);

    bool isBeingLinked() const override { return canTakeMacro() && linkController.getArmedMacro() != nullptr; }
    bool showRange() override;

    // -- Settings that can be any number (a Constant, a Range's Min) ---------
    // One range wide enough for all of them would make a volume of 0.7
    // impossible to turn to, and very loud to try. So the knob goes from 0 to 1,
    // and further, or below 0, as soon as the number does. It never narrows while
    // it's on screen.

    /** Makes it one of those, up to `limit` either way. */
    void setGrowing (double limit);
    bool isGrowing() const noexcept { return growsTo > 0.0; }
    void makeRoomFor (double value);

    /** The knob has just been given more room. */
    std::function<void()> onGrown;

    /** Its number is being dragged, not its knob: that goes on past the knob's end. */
    void startNumberDrag();
    void dragNumber (float pixelsUp, bool fine);

    // -- Editing this parameter from another control -------------------------
    // For a second control over the same parameter (the Sampler's waveform
    // markers): each call does what the matching drag on this slider would.

    /** False while a cable or MIDI drives the parameter (this slider is disabled then too). */
    bool canBeEdited() const noexcept;

    /** A drag has started elsewhere: claims an armed macro, as dragging this slider would. */
    void beginExternalDrag();

    /** Drags the parameter to `value`: sets it, or, while a macro is
        attached, moves the macro's range so the macro lands on it (as
        dragging this slider's body does). */
    void externalDragTo (double value);

    /** The attached macro and its range, or nullptr if none -- for drawing it elsewhere. */
    const gallium::Macro* getAttachedMacro (float& rangeMin, float& rangeMax) const noexcept;

    /** Value-box text: the node's own textFromValueFunction if it set one, else
        valueformat (440 Hz, 1.20 kHz, 12.5 ms), without the unit if that's on a button. */
    juce::String getTextFromValue (double value) override;
    double getValueFromText (const juce::String& text) override;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;

private:
    enum class RangeEdge { none, min, max };

    void timerCallback() override;
    bool isAttached() const noexcept;
    juce::Rectangle<float> trackArea() const;
    void drawArc (juce::Graphics& g, float from, float to, juce::Colour colour); // outside a knob's own ring
    // Not const, even though they don't (conceptually) mutate this slider's
    // own displayed state -- juce::Slider::valueToProportionOfLength() /
    // proportionOfLengthToValue() aren't const-qualified in JUCE itself
    // (confirmed by a real build error, not a guess), so nothing that
    // calls them, directly or transitively, can be const either.
    float xForValue (double value);
    double valueForX (float x);
    RangeEdge hitTestRangeEdge (juce::Point<float> localPos);
    void attachToArmedMacro();
    juce::Range<float> getStartingRange() const;
    juce::String getWholeText (double value); // with its unit, wherever that's shown
    double readWholeText (const juce::String& text);

    // Body-drag (see this class's own comment): translates macroRangeMin
    // and macroRangeMax by the same amount, chosen so the value at `x`
    // becomes the slider's own new displayed value at the macro's
    // *current* knob position, not just moving to wherever `x` happens
    // to fall irrespective of that. A no-op if not currently attached.
    void moveRangeToValueAtX (float x);
    void moveRangeToValue (double targetValue);

    gallium::InputPort& port;
    MacroLinkController& linkController;
    bool macroLinkingAllowed = true;

    // Shift-drag: fine steps, a tenth of the usual movement. Once Shift has
    // been down in a drag, the rest of it moves from where it is rather
    // than jumping to the mouse, so letting go of Shift doesn't lose the
    // fine adjustment.
    double fineDragValue (const juce::MouseEvent& e);
    bool relativeDrag = false, fineWasDown = false;
    juce::Point<float> dragAnchor;
    double anchorProportion = 0.0;

    bool justLinked = false; // by this press, so it does nothing else
    RangeEdge draggingEdge = RangeEdge::none;
    bool draggingBody = false;
    bool overridden = false;
    juce::String shownInstead;
    double growsTo = 0.0;               // see setGrowing()
    double dragged = 0.0, dragStep = 0.0; // see dragNumber()
    bool unitOnButton = false;
    bool wasAttached = false; // to a macro or a cable, when the timer last looked
    juce::Range<float> sweep; // see paint()
};

} // namespace gallium::editor
