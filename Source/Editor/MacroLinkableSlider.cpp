#include "MacroLinkableSlider.h"
#include "ModulationUi.h"
#include "Skin.h"

#include <cmath>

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
    if (! isAttached())
        return;

    port.detachMacro();
    repaint();
}

bool MacroLinkableSlider::isAttached() const noexcept
{
    return port.knobMacro() != nullptr; // on its own, or centring a cable that moves the knob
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
    if (! isAttached())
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

    // A sensible starting range: a spread either side of whatever value
    // this slider was actually showing at the moment it was claimed,
    // rather than always defaulting to a flat 0..1 that might not suit
    // this specific parameter at all -- same reasoning the old port-click
    // based version of this feature used for its own starting range.
    const float current = (float) getValue();
    const float spread = juce::jmax (1.0f, std::abs (current) * 0.5f);

    port.attachMacro (macro, current - spread, current + spread); // keeps a cable that moves the knob

    linkController.setArmedMacro (nullptr); // only one slider can ever claim a single arm gesture
    repaint();
}

bool MacroLinkableSlider::canBeEdited() const noexcept
{
    const auto mode = port.mode.load();
    return mode == gallium::InputSourceMode::constant || mode == gallium::InputSourceMode::macro;
}

void MacroLinkableSlider::beginExternalDrag()
{
    if (! isAttached() && macroLinkingAllowed && linkController.getArmedMacro() != nullptr)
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

void MacroLinkableSlider::showUnassignMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Unassign from Macro");

    // SafePointer guards against this slider (its node deleted, the graph
    // refreshed) being destroyed while the async menu is still open.
    menu.showMenuAsync (juce::PopupMenu::Options(),
        [safeThis = juce::Component::SafePointer<MacroLinkableSlider> (this)] (int result)
        {
            if (safeThis == nullptr || result != 1)
                return;

            safeThis->port.detachMacro();
            safeThis->repaint();
        });
}

void MacroLinkableSlider::paint (juce::Graphics& g)
{
    juce::Slider::paint (g);

    if (port.isModulating())
    {
        // Along the top of the track (a macro's range bar is along the bottom).
        const auto area = trackArea();
        constexpr float barHeight = 4.0f;
        const float barY = area.getY() + 2.0f;
        const auto colour = modulation::colourFor (port);
        const float p0 = port.knobProportion (port.knobCentre());
        const float depth = port.modDepth.load();
        const float x0 = xForProportion (p0);

        // The other way, faintly, for a cable that swings both ways.
        if (! modulation::isUnipolar (port))
        {
            const float xBack = xForProportion (juce::jlimit (0.0f, 1.0f, p0 - depth));
            g.setColour (colour.withAlpha (0.35f));
            g.fillRoundedRectangle (juce::jmin (x0, xBack), barY, std::abs (x0 - xBack), barHeight, barHeight * 0.5f);
        }

        const auto handle = depthHandlePosition();
        g.setColour (colour.withAlpha (0.9f));
        g.fillRoundedRectangle (juce::jmin (x0, handle.x), barY, std::abs (x0 - handle.x), barHeight, barHeight * 0.5f);

        // Where the cable has it right now.
        const float xNow = xForProportion (port.knobProportion (port.lastModulated.load()));
        g.setColour (colour.brighter (0.6f));
        g.fillRect (xNow - 1.0f, barY - 3.0f, 2.0f, barHeight + 6.0f);

        const float r = (hoveringDepth || draggingDepth) ? 4.5f : 3.5f;
        g.setColour (colour);
        g.fillEllipse (handle.x - r, handle.y - r, r * 2.0f, r * 2.0f);

        if (hoveringDepth || draggingDepth)
        {
            const auto text = modulation::depthText (depth);
            g.setFont (juce::FontOptions (10.0f));
            const float w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 8.0f;
            auto box = juce::Rectangle<float> (w, 12.0f).withCentre ({ handle.x, area.getBottom() - 6.0f });
            box = box.withX (juce::jlimit (area.getX(), area.getRight() - w, box.getX()));
            g.setColour (gallium::skin::get().colours.display.withAlpha (0.9f));
            g.fillRoundedRectangle (box, 3.0f);
            g.setColour (colour.brighter (0.4f));
            g.drawText (text, box, juce::Justification::centred, false);
        }
    }

    if (! isAttached())
        return;

    auto* macro = port.macroSource.load();
    if (macro == nullptr)
        return;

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

void MacroLinkableSlider::mouseDown (const juce::MouseEvent& e)
{
    const bool cable = port.mode.load() == gallium::InputSourceMode::connection;

    if (e.mods.isPopupMenu())
    {
        if (cable)
            modulation::showMenu (port, *this, [this] { repaint(); }); // includes unassigning a macro
        else if (isAttached())
            showUnassignMenu();
        return;
    }

    if (cable && ! port.isModulating())
        return; // the cable sets the value: nothing to drag

    if (port.isModulating() && (e.mods.isAltDown() || isNearDepthHandle (e.position)))
    {
        draggingDepth = true;
        depthDragRelative = ! isNearDepthHandle (e.position);
        depthDragStartX = e.position.x;
        depthDragStartDepth = port.modDepth.load();
        repaint();
        return;
    }

    if (cable && ! isAttached() && ! (macroLinkingAllowed && linkController.getArmedMacro() != nullptr))
    {
        juce::Slider::mouseDown (e); // the knob itself: the centre the cable moves around
        return;
    }
    // Otherwise as without a cable: a macro's range bar, or claiming an armed macro.

    if (isAttached())
    {
        draggingEdge = hitTestRangeEdge (e.position);
        if (draggingEdge == RangeEdge::none)
        {
            draggingBody = true;
            moveRangeToValueAtX (e.position.x); // snap immediately, same as clicking anywhere on an ordinary slider's own track
        }
        return;
    }

    if (macroLinkingAllowed && linkController.getArmedMacro() != nullptr)
    {
        awaitingArmDrag = true;
        armGestureStartPos = e.position;
        return; // wait for real movement (see mouseDrag) before treating this as "pick me"
    }

    juce::Slider::mouseDown (e);
}

void MacroLinkableSlider::mouseDrag (const juce::MouseEvent& e)
{
    if (draggingDepth)
    {
        // From the dot: the depth follows the mouse. Alt-drag from anywhere:
        // the depth moves with the mouse from where it was. Shift: finer.
        const auto area = trackArea();
        const float width = juce::jmax (1.0f, area.getWidth());
        const float fine = e.mods.isShiftDown() ? 0.25f : 1.0f;
        float depth;
        if (depthDragRelative || e.mods.isShiftDown())
            depth = depthDragStartDepth + (e.position.x - depthDragStartX) / width * fine;
        else
            depth = juce::jlimit (0.0f, 1.0f, (e.position.x - area.getX()) / width) - port.knobProportion (port.knobCentre());
        port.modDepth = juce::jlimit (-1.0f, 1.0f, depth);
        repaint();
        return;
    }

    if (port.mode.load() == gallium::InputSourceMode::connection && ! port.isModulating())
        return;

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
        moveRangeToValueAtX (e.position.x);
        return;
    }

    if (awaitingArmDrag)
    {
        if (e.position.getDistanceFrom (armGestureStartPos) >= armDragThreshold)
        {
            awaitingArmDrag = false;
            attachToArmedMacro();
        }
        return;
    }

    if (isAttached())
        return;

    juce::Slider::mouseDrag (e);
}

void MacroLinkableSlider::mouseUp (const juce::MouseEvent& e)
{
    if (draggingDepth)
    {
        draggingDepth = false;
        repaint();
        return;
    }

    if (port.mode.load() == gallium::InputSourceMode::connection && ! port.isModulating())
        return;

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

    if (awaitingArmDrag)
    {
        awaitingArmDrag = false; // released without enough movement to count as "pick me"
        return;
    }

    if (isAttached())
        return;

    juce::Slider::mouseUp (e);
}

void MacroLinkableSlider::publishKnob()
{
    // The socket learns this slider's scale, so a cable can move the knob
    // along it -- not for a slider showing something other than the
    // socket's own value (a BPM step index), which can't be modulated.
    if (! macroLinkingAllowed || getSliderStyle() != juce::Slider::LinearHorizontal || getMaximum() <= getMinimum())
    {
        port.hasKnob = false;
        return;
    }
    port.setKnob ((float) getMinimum(), (float) getMaximum(), (float) getSkewFactor());
}

float MacroLinkableSlider::xForProportion (float proportion) const
{
    const auto area = trackArea();
    return area.getX() + juce::jlimit (0.0f, 1.0f, proportion) * area.getWidth();
}

juce::Point<float> MacroLinkableSlider::depthHandlePosition() const
{
    const auto area = trackArea();
    const float p0 = port.knobProportion (port.knobCentre());
    return { xForProportion (p0 + port.modDepth.load()), area.getY() + 4.0f };
}

bool MacroLinkableSlider::isNearDepthHandle (juce::Point<float> p) const
{
    if (! port.isModulating())
        return false;
    const auto h = depthHandlePosition();
    return std::abs (p.x - h.x) <= 7.0f && std::abs (p.y - h.y) <= 6.0f;
}

void MacroLinkableSlider::mouseMove (const juce::MouseEvent& e)
{
    const bool near = isNearDepthHandle (e.position);
    if (near != hoveringDepth)
    {
        hoveringDepth = near;
        setMouseCursor (near ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
    juce::Slider::mouseMove (e);
}

void MacroLinkableSlider::mouseExit (const juce::MouseEvent& e)
{
    if (hoveringDepth)
    {
        hoveringDepth = false;
        repaint();
    }
    juce::Slider::mouseExit (e);
}

void MacroLinkableSlider::timerCallback()
{
    publishKnob();

    const auto mode = port.mode.load();

    // A cable plugged in: its own tooltip, and the slider's own back after.
    if (mode == gallium::InputSourceMode::connection)
    {
        if (! ownTooltipSaved)
        {
            ownTooltip = getTooltip();
            ownTooltipSaved = true;
        }
        setTooltip (modulation::tooltipFor (port));
    }
    else if (ownTooltipSaved)
    {
        setTooltip (ownTooltip);
        ownTooltipSaved = false;
    }

    if (mode == gallium::InputSourceMode::connection)
    {
        // Enabled either way, so right-click can switch how the cable acts;
        // dimmed while the cable sets the value and the knob does nothing.
        setEnabled (true);
        const bool modulating = port.isModulating();
        setAlpha (modulating ? 1.0f : 0.45f);
        setTextBoxIsEditable (modulating);

        if (modulating)
        {
            if (! isMouseButtonDown() && ! draggingDepth && draggingEdge == RangeEdge::none && ! draggingBody)
                setValue ((double) port.knobCentre(), juce::dontSendNotification); // a macro turning it, or after an undo
            const float now = port.lastModulated.load();
            if (now != lastShownModulated)
            {
                lastShownModulated = now;
                repaint();
            }
        }
        return;
    }

    setAlpha (1.0f);
    setTextBoxIsEditable (true);

    if (mode == gallium::InputSourceMode::macro)
    {
        // Stays enabled/interactive -- for dragging the range handles or
        // the slider's own body (both still read this same `mode`, just
        // via mouseDown/mouseDrag directly rather than this timer) and
        // right-click-to-unassign. The overlaid range bar is what visually
        // distinguishes this from a plain, freely-draggable slider, not a
        // greyed-out disabled look, since one's still genuinely needed here.
        setEnabled (true);

        if (draggingEdge == RangeEdge::none && ! draggingBody && ! isMouseButtonDown())
        {
            if (auto* macro = port.macroSource.load())
            {
                const float lo = port.macroRangeMin.load();
                const float hi = port.macroRangeMax.load();
                const float t = macro->value.load();
                setValue ((double) (lo + t * (hi - lo)), juce::dontSendNotification);
            }
        }
        return;
    }

    // connection/midi: nothing for the user to interact with here, the
    // signal already takes precedence at the DSP level regardless --
    // disabling is UI polish so the slider doesn't look draggable while
    // silently doing nothing. constant: ordinary, freely usable slider.
    setEnabled (mode == gallium::InputSourceMode::constant);
}

} // namespace gallium::editor
