#pragma once

#include <JuceHeader.h>
#include "MacroLinkController.h"
#include "../Graph/Node.h"

namespace gallium::editor
{

/**
    A juce::Slider that can be attached to a macro directly, Serum-style:
    while a macro is "armed" (see MacroLinkController), dragging this
    slider claims it -- no separate dialog, no port-dot click needed.
    Once attached, a coloured bar overlaid on the slider's own track
    shows the range the macro will sweep this parameter across, with its
    two edges directly draggable to adjust that range at any time, and
    the slider's own displayed position tracks the macro's live output
    (via a polling Timer) rather than sitting still while the parameter
    it represents is actually moving somewhere else entirely.

    A deliberate drag, not a bare click, is what claims an armed macro --
    mouseDown while armed only records where the gesture started;
    mouseDrag only commits the attachment once the mouse has actually
    moved past armDragThreshold. This is what "indicate which one by
    simply moving it" means mechanically: the movement itself is the
    signal, with just enough of a threshold that clicking a slider for
    some unrelated reason (giving it focus, say) while a macro happens to
    be armed doesn't silently steal it.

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
    click still offers "Unassign from Macro". This same slider also owns
    its own enabled/disabled state for the connection/MIDI modes every
    InputPort already has -- consolidating what used to be a separate
    polling Timer on each owning node component into this one, since both
    needs read the same `mode` atomic at the same cadence anyway.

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
                             private juce::Timer
{
public:
    MacroLinkableSlider (gallium::InputPort& portToControl, MacroLinkController& controller);
    ~MacroLinkableSlider() override;

    /** Gates whether an armed macro can be claimed by dragging this slider -- see this class's own comment for why a slider might need to say no sometimes. Doesn't itself detach an existing attachment; call forceDetach() for that. */
    void setMacroLinkingAllowed (bool allowed) noexcept { macroLinkingAllowed = allowed; }

    /** Unconditionally clears any macro attachment (mode -> constant, macroSource -> nullptr) -- a no-op if not currently attached. */
    void forceDetach();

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

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;

private:
    // -- EXPERIMENT: per-socket modulation depth (see ModulationUi.h) --
    // While a cable moves this knob, a bar in the cable's colour runs from
    // the knob to where the cable's full swing takes it (and faintly the
    // other way, for a cable that swings both ways), with a dot at its end
    // to drag; a tick shows where the cable has it right now. Alt-drag
    // anywhere also sets the depth. While a cable sets the value instead,
    // the slider is dimmed and only right-click does anything.
    void publishKnob();
    float xForProportion (float proportion) const;
    juce::Point<float> depthHandlePosition() const;
    bool isNearDepthHandle (juce::Point<float> p) const;
    bool draggingDepth = false, depthDragRelative = false, hoveringDepth = false;
    float depthDragStartX = 0.0f, depthDragStartDepth = 0.0f;
    float lastShownModulated = 0.0f;
    juce::String ownTooltip;
    bool ownTooltipSaved = false;

    enum class RangeEdge { none, min, max };

    void timerCallback() override;
    bool isAttached() const noexcept;
    juce::Rectangle<float> trackArea() const;
    // Not const, even though they don't (conceptually) mutate this slider's
    // own displayed state -- juce::Slider::valueToProportionOfLength() /
    // proportionOfLengthToValue() aren't const-qualified in JUCE itself
    // (confirmed by a real build error, not a guess), so nothing that
    // calls them, directly or transitively, can be const either.
    float xForValue (double value);
    double valueForX (float x);
    RangeEdge hitTestRangeEdge (juce::Point<float> localPos);
    void attachToArmedMacro();
    void showUnassignMenu();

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

    bool awaitingArmDrag = false;
    juce::Point<float> armGestureStartPos;
    static constexpr float armDragThreshold = 4.0f;

    RangeEdge draggingEdge = RangeEdge::none;
    bool draggingBody = false;
};

} // namespace gallium::editor
