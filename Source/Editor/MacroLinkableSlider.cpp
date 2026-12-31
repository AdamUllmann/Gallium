#include "MacroLinkableSlider.h"
#include "NodeComponent.h"
#include "Skin.h"
#include "ValueFormat.h"

#include <cmath>
#include <utility>

namespace gallium::editor
{

MacroLinkableSlider::MacroLinkableSlider (gallium::InputPort& portToControl, MacroLinkController& controller)
    : port (portToControl), linkController (controller)
{
    startTimerHz (20);
}

MacroLinkableSlider::~MacroLinkableSlider()
{
    stopTimer();
}

void MacroLinkableSlider::forceDetach()
{
    port.releaseMacro();
    repaint();
}

bool MacroLinkableSlider::isAttached() const noexcept
{
    return port.mode.load() == gallium::InputSourceMode::macro;
}

juce::Rectangle<float> MacroLinkableSlider::trackArea() const
{
    // Every macro-linkable slider in this project is set up with
    // TextBoxLeft (see e.g. FilterNodeComponent's own setup), so the
    // track is simply whatever's left after that -- getTextBoxWidth() is
    // queried rather than assumed fixed, since different node components
    // configure slightly different widths.
    return getLocalBounds().toFloat().withTrimmedLeft ((float) getTextBoxWidth());
}

float MacroLinkableSlider::xForValue (double value)
{
    const auto area = trackArea();
    const float proportion = (float) valueToProportionOfLength (value);
    return area.getX() + proportion * area.getWidth();
}

double MacroLinkableSlider::valueForX (float x)
{
    const auto area = trackArea();
    const float proportion = area.getWidth() > 0.0f
        ? juce::jlimit (0.0f, 1.0f, (x - area.getX()) / area.getWidth())
        : 0.0f;
    return proportionOfLengthToValue ((double) proportion);
}

MacroLinkableSlider::RangeEdge MacroLinkableSlider::hitTestRangeEdge (juce::Point<float> localPos)
{
    if (! isAttached() || isRotary()) // a knob is too small for that: its menu has a box to set them in
        return RangeEdge::none;

    const float xMin = xForValue ((double) port.macroRangeMin.load());
    const float xMax = xForValue ((double) port.macroRangeMax.load());

    constexpr float hitRadius = 8.0f;
    const float distToMin = std::abs (localPos.x - xMin);
    const float distToMax = std::abs (localPos.x - xMax);

    if (distToMin <= hitRadius && distToMin <= distToMax)
        return RangeEdge::min;
    if (distToMax <= hitRadius)
        return RangeEdge::max;
    return RangeEdge::none;
}

void MacroLinkableSlider::attachToArmedMacro()
{
    auto* macro = linkController.getArmedMacro();
    if (macro == nullptr)
        return;

    macrolinks::link (port, *macro, getStartingRange());
    linkController.setArmedMacro (nullptr); // only one slider can ever claim a single arm gesture
    repaint();
}

juce::Range<float> MacroLinkableSlider::getStartingRange() const
{
    // Some way either side of the value, but within the slider, so both
    // ends of the bar are there to drag.
    const float current = (float) getValue();
    const float spread = juce::jmax (1.0f, std::abs (current) * 0.5f);
    return { juce::jmax ((float) getMinimum(), current - spread), juce::jmin ((float) getMaximum(), current + spread) };
}

macrolinks::Target MacroLinkableSlider::getMacroTarget (juce::Component& owner, juce::Rectangle<int> area)
{
    return { owner, area, port, getStartingRange(),
             { [this] (double value) { return getWholeText (value); },
               [this] (const juce::String& text) { return readWholeText (text); },
               [this] (double value) { return juce::jlimit (getMinimum(), getMaximum(), value); } },
             isRotary(), // where they can't be dragged
             getNormalisableRange() };
}

bool MacroLinkableSlider::canBeEdited() const noexcept
{
    const auto mode = port.mode.load();
    return mode == gallium::InputSourceMode::constant || mode == gallium::InputSourceMode::macro;
}

void MacroLinkableSlider::beginExternalDrag()
{
    if (canTakeMacro() && linkController.getArmedMacro() != nullptr)
        attachToArmedMacro();
}

void MacroLinkableSlider::externalDragTo (double value)
{
    if (! canBeEdited())
        return;

    value = juce::jlimit (getMinimum(), getMaximum(), value);

    if (isAttached())
        moveRangeToValue (value);
    else
        setValue (value, juce::sendNotificationSync);
}

const gallium::Macro* MacroLinkableSlider::getAttachedMacro (float& rangeMin, float& rangeMax) const noexcept
{
    if (! isAttached())
        return nullptr;

    rangeMin = port.macroRangeMin.load();
    rangeMax = port.macroRangeMax.load();
    return port.macroSource.load();
}

void MacroLinkableSlider::moveRangeToValueAtX (float x)
{
    moveRangeToValue (valueForX (x));
}

void MacroLinkableSlider::moveRangeToValue (double targetValue)
{
    if (! isAttached())
        return;

    auto* macro = port.macroSource.load();
    if (macro == nullptr)
        return; // shouldn't happen while attached, but resolve() itself never trusts this pointer unchecked either, so neither does this

    const double t = (double) macro->value.load();
    const double lo = (double) port.macroRangeMin.load();
    const double hi = (double) port.macroRangeMax.load();
    const double width = hi - lo;

    // Solve for the new lower bound that keeps the macro's own *current*
    // knob position (t, unchanged by this gesture -- only the window it's
    // mapped through moves) landing on targetValue within the new
    // [newLo, newHi] range: newLo + t * width == targetValue. Since
    // newHi is newLo + this same width, both bounds necessarily shift by
    // the same amount -- a pure translation, never a resize, regardless
    // of where t happens to sit.
    const double newLo = targetValue - t * width;

    port.macroRangeMin = (float) newLo;
    port.macroRangeMax = (float) (newLo + width);

    // Reflects the drag immediately rather than waiting for the next
    // timerCallback() tick -- dontSendNotification since this is a
    // display update following a mode this slider itself already knows
    // about, not a new user edit that needs its own onValueChange.
    setValue (targetValue, juce::dontSendNotification);
    repaint();
}

void MacroLinkableSlider::paint (juce::Graphics& g)
{
    juce::Slider::paint (g);

    // What a cable sweeps it across, when that's too fast for the thumb to follow.
    if (! canBeEdited() && macroLinkingAllowed && ! sweep.isEmpty() && isHorizontal())
    {
        const auto at = [this] (float v) { return (float) getPositionOfValue (juce::jlimit (getMinimum(), getMaximum(), (double) v)); };
        const float left = at (sweep.getStart()), right = at (sweep.getEnd());
        const float y = (float) getLookAndFeel().getSliderLayout (*this).sliderBounds.getCentreY();
        g.setColour (gallium::skin::get().colours.trace.withAlpha (0.45f));
        g.fillRoundedRectangle (left, y - 4.0f, juce::jmax (1.0f, right - left), 8.0f, 4.0f);
    }

    if (isRotary() && ! canBeEdited() && macroLinkingAllowed && ! sweep.isEmpty())
        drawArc (g, sweep.getStart(), sweep.getEnd(), gallium::skin::get().colours.trace.withAlpha (0.6f));

    if (! isAttached())
        return;

    auto* macro = port.macroSource.load();
    if (macro == nullptr)
        return;

    if (isRotary())
    {
        drawArc (g, port.macroRangeMin.load(), port.macroRangeMax.load(), macro->colour);
        return;
    }

    const float xMin = xForValue ((double) port.macroRangeMin.load());
    const float xMax = xForValue ((double) port.macroRangeMax.load());
    const float barLeft = juce::jmin (xMin, xMax);
    const float barRight = juce::jmax (xMin, xMax);

    const auto area = trackArea();
    constexpr float barHeight = 4.0f;
    const float barY = area.getBottom() - barHeight - 2.0f;

    g.setColour (macro->colour.withAlpha (0.85f));
    g.fillRoundedRectangle (barLeft, barY, barRight - barLeft, barHeight, barHeight * 0.5f);

    g.setColour (macro->colour);
    g.fillEllipse (xMin - 3.0f, barY + barHeight * 0.5f - 3.0f, 6.0f, 6.0f);
    g.fillEllipse (xMax - 3.0f, barY + barHeight * 0.5f - 3.0f, 6.0f, 6.0f);
}

void MacroLinkableSlider::drawArc (juce::Graphics& g, float from, float to, juce::Colour colour)
{
    const auto knob = getLookAndFeel().getSliderLayout (*this).sliderBounds.toFloat();
    const auto turn = getRotaryParameters();
    const auto angleOf = [&] (float v)
    {
        const auto along = (float) valueToProportionOfLength (juce::jlimit (getMinimum(), getMaximum(), (double) v));
        return turn.startAngleRadians + along * (turn.endAngleRadians - turn.startAngleRadians);
    };
    const float a = angleOf (from), b = angleOf (to), radius = juce::jmin (knob.getWidth(), knob.getHeight()) * 0.5f - 1.25f;
    juce::Path arc;
    arc.addCentredArc (knob.getCentreX(), knob.getCentreY(), radius, radius, 0.0f, juce::jmin (a, b) - 0.04f, juce::jmax (a, b) + 0.04f, true);
    g.setColour (colour);
    g.strokePath (arc, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void MacroLinkableSlider::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (isAttached() || canTakeMacro() || (canBeMoved() && port.mode.load() == gallium::InputSourceMode::connection))
            macrolinks::showMenu (getMacroTarget (*this, isRotary() ? getLocalBounds() : trackArea().toNearestInt()), linkController);
        return;
    }

    if (canTakeMacro() && linkController.getArmedMacro() != nullptr)
    {
        justLinked = true;
        attachToArmedMacro();
        if (isRotary())
            macrolinks::showRangeBox (getMacroTarget (*this, getLocalBounds()));
        return;
    }

    if (isAttached())
    {
        draggingEdge = hitTestRangeEdge (e.position);
        if (draggingEdge == RangeEdge::none)
        {
            draggingBody = true;
            relativeDrag = false;
            if (! isRotary())
                moveRangeToValueAtX (e.position.x); // snap immediately, same as clicking anywhere on an ordinary slider's own track
        }
        return;
    }

    relativeDrag = false;
    juce::Slider::mouseDown (e);
}

void MacroLinkableSlider::mouseDrag (const juce::MouseEvent& e)
{
    if (draggingEdge != RangeEdge::none)
    {
        const double newValue = valueForX (e.position.x);
        if (draggingEdge == RangeEdge::min)
            port.macroRangeMin = (float) newValue;
        else
            port.macroRangeMax = (float) newValue;
        repaint();
        return;
    }

    if (draggingBody)
    {
        if (isRotary())
            moveRangeToValue (fineDragValue (e));
        else
            moveRangeToValueAtX (e.position.x);
        return;
    }

    if (justLinked || isAttached())
        return;

    if (e.mods.isShiftDown() || relativeDrag)
    {
        setValue (fineDragValue (e), juce::sendNotificationSync);
        return;
    }

    juce::Slider::mouseDrag (e);
}

double MacroLinkableSlider::fineDragValue (const juce::MouseEvent& e)
{
    const bool fine = e.mods.isShiftDown();
    if (! relativeDrag || fine != fineWasDown)
    {
        relativeDrag = true;
        fineWasDown = fine;
        dragAnchor = e.position;
        anchorProportion = valueToProportionOfLength (getValue());
    }

    // Along the slider, as it's normally dragged: across, up, or (a knob) either.
    const auto moved = e.position - dragAnchor;
    const auto bounds = getLookAndFeel().getSliderLayout (*this).sliderBounds;
    double distance = 0.0, fullTravel = 1.0;
    if (isHorizontal())
    {
        distance = moved.x;
        fullTravel = bounds.getWidth();
    }
    else if (isVertical())
    {
        distance = -moved.y;
        fullTravel = bounds.getHeight();
    }
    else
    {
        distance = moved.x - moved.y;
        fullTravel = getMouseDragSensitivity();
    }

    const double proportion = anchorProportion + distance / juce::jmax (1.0, fullTravel) * (fine ? 0.1 : 1.0);
    return proportionOfLengthToValue (juce::jlimit (0.0, 1.0, proportion));
}

void MacroLinkableSlider::mouseUp (const juce::MouseEvent& e)
{
    if (draggingEdge != RangeEdge::none)
    {
        draggingEdge = RangeEdge::none;
        return;
    }

    if (draggingBody)
    {
        draggingBody = false;
        return;
    }

    if (std::exchange (justLinked, false) || isAttached())
        return;

    juce::Slider::mouseUp (e);
}

void MacroLinkableSlider::mouseDoubleClick (const juce::MouseEvent& e)
{
    // Back to its default (NodeComponent::setUpDoubleClicks()), unless a
    // macro has it, or it's showing something else for now, such as a step
    // of a tempo-synced rate.
    if (! e.mods.isPopupMenu() && macroLinkingAllowed && ! overridden && ! isAttached() && canBeEdited())
        juce::Slider::mouseDoubleClick (e);
}

void MacroLinkableSlider::setOverridden (bool isOverridden, const juce::String& inItsPlace)
{
    overridden = isOverridden;
    shownInstead = isOverridden ? inItsPlace : juce::String();
    // In the colour of what sets it, as its socket is (GalliumLookAndFeel::drawLabel()).
    if (shownInstead == "MIDI")
        getProperties().set ("boxColour", "portMidi");
    else
        getProperties().remove ("boxColour");
    timerCallback();
    updateText();
    if (auto* parent = getParentComponent())
        parent->repaint(); // its name is on the node
}

bool MacroLinkableSlider::showRange()
{
    if (! isAttached())
        return false;
    macrolinks::showRangeBox (getMacroTarget (*this, getLocalBounds()));
    return true;
}

void MacroLinkableSlider::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return; // not drawn: see NodeComponent::isHiddenInOverview()

    if (overridden)
    {
        setEnabled (false);
        return;
    }

    const auto mode = port.mode.load();

    if (mode == gallium::InputSourceMode::macro)
    {
        // Stays enabled/interactive -- for dragging the range handles or
        // the slider's own body (both still read this same `mode`, just
        // via mouseDown/mouseDrag directly rather than this timer) and
        // right-click-to-unassign. The overlaid range bar is what visually
        // distinguishes this from a plain, freely-draggable slider, not a
        // greyed-out disabled look, since one's still genuinely needed here.
        setEnabled (true);
        wasAttached = true;

        if (draggingEdge == RangeEdge::none && ! draggingBody && ! isMouseButtonDown())
        {
            if (auto* macro = port.macroSource.load())
            {
                const float lo = port.macroRangeMin.load();
                const float hi = port.macroRangeMax.load();
                const float t = macro->value.load();
                makeRoomFor ((double) lo);
                makeRoomFor ((double) hi);
                setValue ((double) (lo + t * (hi - lo)), juce::dontSendNotification);
            }
        }
        return;
    }

    // Its macro or cable let go of it: show the number it was left with.
    if (mode == gallium::InputSourceMode::constant && std::exchange (wasAttached, false))
    {
        startTimerHz (20);
        if (macroLinkingAllowed)
        {
            makeRoomFor ((double) port.constantValue.load());
            setValue (port.constantValue.load(), juce::dontSendNotification);
        }
    }

    // connection/midi: nothing for the user to interact with here, the
    // signal already takes precedence at the DSP level regardless --
    // disabling is UI polish so the slider doesn't look draggable while
    // silently doing nothing. It still shows where the signal has it.
    // constant: ordinary, freely usable slider.
    setEnabled (mode == gallium::InputSourceMode::constant);

    if (mode != gallium::InputSourceMode::constant && macroLinkingAllowed)
    {
        wasAttached = true;
        if (getTimerInterval() > 1000 / 30)
            startTimerHz (30);

        // Swept too fast to follow, it stays in the middle. Three digits
        // are as many as anyone can read off a moving number.
        const auto live = port.getShown();
        makeRoomFor ((double) live.low);
        makeRoomFor ((double) live.high);
        const double middle = proportionOfLengthToValue (0.5 * (valueToProportionOfLength (juce::jlimit (getMinimum(), getMaximum(), (double) live.low))
                                                                + valueToProportionOfLength (juce::jlimit (getMinimum(), getMaximum(), (double) live.high))));
        const double now = live.high > live.low ? middle : (double) live.now;
        const double digit = juce::exactlyEqual (now, 0.0) ? 1.0 : std::pow (10.0, std::floor (std::log10 (std::abs (now))) - 2.0);
        setValue (std::round (now / digit) * digit, juce::dontSendNotification);

        if (! juce::exactlyEqual (sweep.getStart(), live.low) || ! juce::exactlyEqual (sweep.getEnd(), live.high))
        {
            sweep = { live.low, live.high };
            repaint();
        }
    }
}

void MacroLinkableSlider::setGrowing (double limit)
{
    growsTo = limit;
    setRange (0.0, 1.0, 0.001);
}

void MacroLinkableSlider::makeRoomFor (double value)
{
    if (! isGrowing() || (value >= getMinimum() && value <= getMaximum()))
        return;

    const double largest = juce::jmax (std::abs (value), std::abs (getMinimum()), getMaximum());
    double limit = 1.0;
    for (int i = 0; limit < largest && limit < growsTo; ++i)
        limit *= i % 3 == 1 ? 2.5 : 2.0; // 1, 2, 5, 10, 20, 50...
    limit = juce::jmin (limit, growsTo);

    const double lowest = value < 0.0 || getMinimum() < 0.0 ? -limit : 0.0;
    if (juce::exactlyEqual (limit, getMaximum()) && juce::exactlyEqual (lowest, getMinimum()))
        return;
    setRange (lowest, limit, 0.001);
    if (onGrown)
        onGrown();
}

void MacroLinkableSlider::startNumberDrag()
{
    // About a hundredth of the number for each pixel, in a round step, as in a NumberBox.
    dragged = getValue();
    const double size = std::abs (dragged);
    dragStep = size < 1.0 ? 0.01 : std::pow (10.0, std::floor (std::log10 (size))) * 0.01;
}

void MacroLinkableSlider::dragNumber (float pixelsUp, bool fine)
{
    const double grid = dragStep * (fine ? 0.1 : 1.0);
    dragged += (double) pixelsUp * grid;
    const double value = juce::jlimit (-growsTo, growsTo, std::round (dragged / grid) * grid);
    makeRoomFor (value);
    externalDragTo (value);
}

namespace
{
    /** "1.20 kHz" as its number and its unit. A note length ("1/8 t") has none. */
    std::pair<juce::String, juce::String> splitUnit (const juce::String& text)
    {
        for (const char* unit : { " kHz", " Hz", " ms", " s", " smp", " dB" })
            if (text.endsWith (unit))
                return { text.dropLastCharacters ((int) juce::String (unit).length()), juce::String (unit).trim() };
        return { text, {} };
    }
}

void MacroLinkableSlider::setUnitOnButton (bool isOnButton)
{
    unitOnButton = isOnButton;
    updateText();
}

juce::String MacroLinkableSlider::getUnitOf (double value) { return splitUnit (getWholeText (value)).second; }

juce::String MacroLinkableSlider::getWholeText (double value)
{
    if (textFromValueFunction != nullptr)
        return juce::Slider::getTextFromValue (value);
    return gallium::editor::valueformat::toText (value, getTextValueSuffix(), getInterval());
}

double MacroLinkableSlider::readWholeText (const juce::String& text)
{
    if (valueFromTextFunction != nullptr)
        return juce::Slider::getValueFromText (text);
    return gallium::editor::valueformat::fromText (text, getTextValueSuffix());
}

juce::String MacroLinkableSlider::getTextFromValue (double value)
{
    if (shownInstead.isNotEmpty())
        return shownInstead;
    const auto text = getWholeText (value);
    return unitOnButton ? splitUnit (text).first : text;
}

double MacroLinkableSlider::getValueFromText (const juce::String& text)
{
    if (isGrowing())
    {
        const double typed = readWholeText (text);
        makeRoomFor (typed);
        return typed;
    }

    // The box only has the number, so one typed by itself is in the unit on the
    // button: 1.5 beside kHz is 1500 Hz. Unless that's further than it goes, as
    // 440 there would be: then it's in Hz.
    if (unitOnButton && valueFromTextFunction == nullptr && ! text.containsAnyOf ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"))
        if (const double asShown = readWholeText (text + " " + getUnitOf (getValue())); asShown <= getMaximum() && asShown >= getMinimum())
            return asShown;
    return readWholeText (text);
}

} // namespace gallium::editor
