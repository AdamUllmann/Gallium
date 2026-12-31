#include "RangeNodeComponent.h"
#include "NodeComponent.h"
#include "Skin.h"

#include <cmath>

#include <functional>

namespace gallium::editor
{

namespace
{
    constexpr float sliderRangeLimit = 20000.0f; // comfortably covers a frequency-scale use (matches FilterNode::maxCutoffHz), typed entry covers anything wider

    // Takes juce::Slider& (not MacroLinkableSlider&) since every call here
    // passes a MacroLinkableSlider, which is-a juce::Slider, and every
    // method used below is an ordinary base-class Slider method -- no
    // need for a more specific parameter type.
    void setUpValueSlider (juce::Slider& slider, gallium::InputPort& port, std::function<void()> onChange)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
        slider.setRange (-(double) sliderRangeLimit, (double) sliderRangeLimit, 0.01);
        slider.setValue (port.constantValue.load(), juce::dontSendNotification);
        slider.onValueChange = std::move (onChange);
    }
}

// -- The graph ----------------------------------------------------------------------

namespace
{
    constexpr float handleRadius = 4.0f;
    constexpr float sliderLimit = 20000.0f; // the sliders' own range, below

    /** Short enough for a small graph: 20, 0.25, 1.5k, 20k. */
    juce::String compact (float v)
    {
        const float a = std::abs (v);
        if (a >= 10000.0f) return juce::String (juce::roundToInt (v / 1000.0f)) + "k"; // (String (x, 0) wouldn't round)
        if (a >= 1000.0f)  return juce::String (v / 1000.0f, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + "k";
        if (a >= 100.0f)   return juce::String (juce::roundToInt (v));
        if (a >= 10.0f)    return juce::String (v, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
        return juce::String (v, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
    }
}

RangeDisplay::RangeDisplay (gallium::RangeNode& node, std::function<void (Handle, float)> setter)
    : range (node), setValue (std::move (setter))
{
    fitView (current());
    startTimerHz (30);
}

RangeDisplay::~RangeDisplay() { stopTimer(); }

gallium::InputPort& RangeDisplay::portFor (Handle h) const
{
    return h == Handle::min ? range.minInput : h == Handle::max ? range.maxInput : range.midInput;
}

bool RangeDisplay::isEditable (Handle h) const
{
    if (h == Handle::none || (h == Handle::mid && ! range.getLogMode()))
        return false;
    return portFor (h).mode.load (std::memory_order_relaxed) == gallium::InputSourceMode::constant;
}

RangeDisplay::Values RangeDisplay::current() const
{
    // A plain value is read straight from its socket, so a drag shows at
    // once; a wired one shows what the node last got from it.
    const auto value = [this] (gallium::InputPort& port, float last)
    {
        return port.mode.load (std::memory_order_relaxed) == gallium::InputSourceMode::constant
            ? port.constantValue.load (std::memory_order_relaxed) : last;
    };

    Values v;
    v.min = value (range.minInput, range.getLastMin());
    v.max = value (range.maxInput, range.getLastMax());
    v.mid = value (range.midInput, range.getLastMid());
    v.input = juce::jlimit (range.isFromZero() ? 0.0f : -1.0f, 1.0f, range.getLastInput());
    v.live = range.hasRunOnce() && range.valueInput.mode.load (std::memory_order_relaxed) != gallium::InputSourceMode::constant;
    return v;
}

float RangeDisplay::valueOf (Handle h, const Values& v) const
{
    return h == Handle::min ? v.min : h == Handle::max ? v.max : v.mid;
}

juce::Rectangle<float> RangeDisplay::plotArea() const
{
    return getLocalBounds().toFloat().reduced (handleRadius + 3.0f, handleRadius + 2.0f);
}

float RangeDisplay::yFor (float value) const
{
    const auto a = plotArea();
    return a.getBottom() - (value - viewLo) / (viewHi - viewLo) * a.getHeight();
}

float RangeDisplay::valueAtY (float y) const
{
    const auto a = plotArea();
    return viewLo + (a.getBottom() - y) / a.getHeight() * (viewHi - viewLo);
}

juce::Point<float> RangeDisplay::handlePosition (Handle h, const Values& v) const
{
    const auto a = plotArea();
    const float x = h == Handle::min ? a.getX() : h == Handle::max ? a.getRight() : a.getCentreX();
    return { x, yFor (valueOf (h, v)) };
}

RangeDisplay::Handle RangeDisplay::handleAt (juce::Point<float> p) const
{
    const auto v = current();
    Handle best = Handle::none;
    float bestDistance = 10.0f; // generous: the handles are small
    for (auto h : { Handle::min, Handle::max, Handle::mid })
    {
        if (h == Handle::mid && ! range.getLogMode())
            continue;
        const float d = handlePosition (h, v).getDistanceFrom (p);
        if (d < bestDistance) { bestDistance = d; best = h; }
    }
    return best;
}

void RangeDisplay::fitView (const Values& v)
{
    float lo = juce::jmin (v.min, v.max), hi = juce::jmax (v.min, v.max);
    if (range.getLogMode())
    {
        lo = juce::jmin (lo, v.mid);
        hi = juce::jmax (hi, v.mid);
    }
    if (hi - lo < 1.0e-6f)
    {
        const float pad = juce::jmax (0.5f, std::abs (lo) * 0.1f);
        lo -= pad;
        hi += pad;
    }
    viewLo = lo;
    viewHi = hi;
}

void RangeDisplay::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return; // not drawn: see NodeComponent::isHiddenInOverview()

    // Repaint only when something shown has changed.
    const auto v = current();
    if (dragging == Handle::none)
        fitView (v);

    const auto state = juce::String (v.min) + "|" + juce::String (v.max) + "|" + juce::String (v.mid) + "|"
                     + juce::String (v.live ? v.input : 9.0f) + "|" + juce::String ((int) range.getLogMode()) + juce::String ((int) range.isFromZero())
                     + juce::String (viewLo) + juce::String (viewHi);
    if (state != lastShownState)
    {
        lastShownState = state;
        repaint();
    }
}

void RangeDisplay::paint (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    const auto bounds = getLocalBounds().toFloat();
    const float corner = juce::jmin (skin.shape.fieldCorner, 5.0f);
    gallium::skin::drawDisplayBackground (g, bounds, corner);

    const auto a = plotArea();
    const auto v = current();
    const bool useLog = range.getLogMode(), fromZero = range.isFromZero();
    const float least = fromZero ? 0.0f : -1.0f; // what comes in at the left edge

    // Input 0, down the middle.
    if (! fromZero)
    {
        juce::Path centre;
        centre.startNewSubPath (a.getCentreX(), bounds.getY() + 2.0f);
        centre.lineTo (a.getCentreX(), bounds.getBottom() - 2.0f);
        juce::Path dashed;
        const float dashes[] = { 2.0f, 3.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, centre, dashes, 2);
        g.setColour (skin.colours.textDim.withAlpha (0.3f));
        g.fillPath (dashed);
    }

    // The curve.
    juce::Path curve;
    constexpr int points = 64;
    for (int i = 0; i <= points; ++i)
    {
        const float input = least + (1.0f - least) * (float) i / (float) points;
        const juce::Point<float> p (a.getX() + a.getWidth() * (float) i / (float) points,
                                    yFor (gallium::RangeNode::map (input, v.min, v.max, v.mid, useLog, fromZero)));
        if (i == 0) curve.startNewSubPath (p); else curve.lineTo (p);
    }
    g.setColour (skin.colours.trace);
    g.strokePath (curve, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Where the Input is now.
    if (v.live)
    {
        const juce::Point<float> dot (a.getX() + a.getWidth() * (v.input - least) / (1.0f - least),
                                      yFor (gallium::RangeNode::map (v.input, v.min, v.max, v.mid, useLog, fromZero)));
        g.setColour (skin.colours.playhead.withMultipliedAlpha (0.25f));
        g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (dot));
        g.setColour (skin.colours.playhead);
        g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (dot));
    }

    // Handles: solid if they can be dragged, hollow if their input is wired.
    for (auto h : { Handle::min, Handle::max, Handle::mid })
    {
        if (h == Handle::mid && ! useLog)
            continue;
        gallium::skin::drawGraphHandle (g, handlePosition (h, v), handleRadius, isEditable (h), h == hovered || h == dragging);
    }

    // The value under the mouse (or being dragged), in the corner away from it.
    const auto shown = dragging != Handle::none ? dragging : hovered;
    if (shown != Handle::none)
    {
        const auto name = shown == Handle::min ? "Min " : shown == Handle::max ? "Max " : "Mid ";
        const auto text = juce::String (name) + compact (valueOf (shown, v));
        g.setFont (juce::FontOptions (10.0f));
        const auto pos = handlePosition (shown, v);
        const float w = juce::jmin (bounds.getWidth() - 4.0f, juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 8.0f);
        auto box = juce::Rectangle<float> (w, 13.0f);
        box.setX (pos.x > bounds.getCentreX() ? bounds.getX() + 2.0f : bounds.getRight() - w - 2.0f);
        box.setY (pos.y > bounds.getCentreY() ? bounds.getY() + 2.0f : bounds.getBottom() - 15.0f);
        g.setColour (skin.colours.display.withAlpha (0.85f));
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (skin.colours.text);
        g.drawText (text, box, juce::Justification::centred, true);
    }

    gallium::skin::drawDisplayBorder (g, bounds, corner);
}

bool RangeDisplay::hitTest (int x, int y)
{
    return dragging != Handle::none || handleAt ({ (float) x, (float) y }) != Handle::none;
}

void RangeDisplay::mouseMove (const juce::MouseEvent& e)
{
    const auto h = handleAt (e.position);
    if (h != hovered)
    {
        hovered = h;
        setMouseCursor (isEditable (h) ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void RangeDisplay::mouseExit (const juce::MouseEvent&)
{
    if (hovered != Handle::none && dragging == Handle::none)
    {
        hovered = Handle::none;
        repaint();
    }
}

void RangeDisplay::mouseDown (const juce::MouseEvent& e)
{
    const auto h = handleAt (e.position);
    if (! isEditable (h))
        return;

    dragging = h;
    dragStartValue = valueOf (h, current());
    dragStartY = e.position.y;
    repaint();
}

void RangeDisplay::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == Handle::none)
        return;

    // The value follows the mouse; with Shift, a tenth as fast from where it started.
    float value = e.mods.isShiftDown()
        ? dragStartValue + (valueAtY (e.position.y) - valueAtY (dragStartY)) * 0.1f
        : valueAtY (e.position.y);

    const auto v = current();
    if (dragging == Handle::mid)
    {
        // Strictly between Min and Max, as the curve needs.
        const float lo = juce::jmin (v.min, v.max), hi = juce::jmax (v.min, v.max);
        const float margin = (hi - lo) * 0.001f;
        value = juce::jlimit (lo + margin, juce::jmax (lo + margin, hi - margin), value);
    }

    value = juce::jlimit (-sliderLimit, sliderLimit, value);
    setValue (dragging, value);
    if (dragging != Handle::mid)
        keepMidInside (dragging == Handle::min ? value : v.min, dragging == Handle::max ? value : v.max);
    repaint();
}

void RangeDisplay::keepMidInside (float newMin, float newMax)
{
    // A Min or Max dragged past Mid carries Mid along, just inside the
    // range, so the curve stays a curve. Otherwise Mid keeps its value.
    if (! isEditable (Handle::mid))
        return;
    const float lo = juce::jmin (newMin, newMax), hi = juce::jmax (newMin, newMax);
    const float margin = (hi - lo) * 0.02f;
    const float mid = range.midInput.constantValue.load (std::memory_order_relaxed);
    if (hi - lo > 1.0e-6f && (mid <= lo + margin * 0.5f || mid >= hi - margin * 0.5f))
        setValue (Handle::mid, juce::jlimit (lo + margin, hi - margin, mid));
}

void RangeDisplay::mouseUp (const juce::MouseEvent&)
{
    if (dragging == Handle::none)
        return;
    dragging = Handle::none;
    fitView (current()); // now refit, with the drag done
    repaint();
}

void RangeDisplay::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto h = handleAt (e.position);
    if (! isEditable (h))
        return;

    const auto v = current();
    const float value = h == Handle::min ? 0.0f : h == Handle::max ? 1.0f : (v.min + v.max) * 0.5f;
    setValue (h, value);
    if (h != Handle::mid)
        keepMidInside (h == Handle::min ? value : v.min, h == Handle::max ? value : v.max);
    dragging = Handle::none;
    fitView (current());
    repaint();
}

// -- The node -----------------------------------------------------------------------

RangeNodeComponent::RangeNodeComponent (gallium::RangeNode& rangeNode, MacroLinkController& linkController)
    : NodeComponent (rangeNode), range (rangeNode),
      minSlider (range.minInput, linkController),
      maxSlider (range.maxInput, linkController),
      midSlider (range.midInput, linkController),
      display (rangeNode, [this] (RangeDisplay::Handle h, float value)
      {
          // Through the sliders, so their text and the socket stay in step.
          auto& slider = h == RangeDisplay::Handle::min ? minSlider : h == RangeDisplay::Handle::max ? maxSlider : midSlider;
          slider.setValue (value, juce::sendNotificationSync);
      })
{
    logToggle.setButtonText ("Log");
    logToggle.setToggleState (range.getLogMode(), juce::dontSendNotification);
    logToggle.onClick = [this]
    {
        const bool nowLog = logToggle.getToggleState();
        range.setLogMode (nowLog);

        if (! nowLog)
        {
            // The Mid port is about to stop having a reserved position in
            // this component's own layout (see getVisibleInputCount()) --
            // clear anything wired or macro-attached into it first, the
            // same way NodeGraph::disconnect()/removeMacro() themselves
            // would, so neither NodeGraphCanvas nor midSlider's own
            // overlay keeps referencing a port that no longer has a
            // reserved position. constantValue is deliberately left
            // alone, exactly as disconnecting normally leaves it, so
            // re-checking Log later brings back whatever Mid value was
            // last set here.
            range.midInput.mode = gallium::InputSourceMode::constant;
            range.midInput.sourceNode = nullptr;
            range.midInput.sourceOutputIndex = -1;
            range.midInput.macroSource = nullptr;
        }

        updateSize(); // re-lays-out for the new port count and shows/hides midSlider
    };
    addAndMakeVisible (logToggle);

    zeroToggle.setButtonText ("0-1");
    zeroToggle.setTooltip ("Tick this if what comes in goes from 0 to 1, as an Envelope, Velocity or Mod Wheel does, and not from -1 to 1. At 0 it gives Min");
    zeroToggle.setToggleState (range.isFromZero(), juce::dontSendNotification);
    zeroToggle.onClick = [this] { range.setFromZero (zeroToggle.getToggleState()); };
    addAndMakeVisible (zeroToggle);

    setUpValueSlider (minSlider, range.minInput, [this] { range.minInput.constantValue = (float) minSlider.getValue(); });
    setSliderCaption (minSlider, "Min");
    addAndMakeVisible (minSlider);

    setUpValueSlider (maxSlider, range.maxInput, [this] { range.maxInput.constantValue = (float) maxSlider.getValue(); });
    setSliderCaption (maxSlider, "Max");
    addAndMakeVisible (maxSlider);

    setUpValueSlider (midSlider, range.midInput, [this] { range.midInput.constantValue = (float) midSlider.getValue(); });
    setSliderCaption (midSlider, "Mid");
    addChildComponent (midSlider); // hidden until Log is checked -- see layoutExtraContent()

    addAndMakeVisible (display);

    updateSize();
}

int RangeNodeComponent::getVisibleInputCount() const
{
    // Input, Min, Max are always visible; Mid (always the last port --
    // see RangeNode's own class comment) only counts while Log is
    // checked. A prefix count either way, never a sparse subset.
    return range.getLogMode() ? 4 : 3;
}

int RangeNodeComponent::getExtraContentHeight() const
{
    int height = 8 + 20 + 6   // log checkbox
                + sliderRowHeight + 6 // min slider
                + sliderRowHeight;    // max slider

    if (range.getLogMode())
        height += 6 + sliderRowHeight; // mid slider

    return height;
}

void RangeNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);

    {
        auto row = area.removeFromTop (20);
        logToggle.setBounds (row.removeFromLeft (47));
        zeroToggle.setBounds (row.removeFromLeft (46));
    }
    area.removeFromTop (6);

    // The graph: in the empty space right of the Min/Max/Mid socket names
    // and the ticks, from the second socket row down to the Log row --
    // where the Oscillator keeps its waveform picture too.
    {
        const auto rows = getPortRowArea (1);
        const int left = juce::jmax (104, getWidth() / 2);
        display.setBounds (juce::Rectangle<int>::leftTopRightBottom (left, rows.getY() + 2, getWidth() - 10, logToggle.getBottom()));
    }

    minSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);

    maxSlider.setBounds (area.removeFromTop (sliderRowHeight));

    const bool logMode = range.getLogMode();
    midSlider.setVisible (logMode);

    if (logMode)
    {
        area.removeFromTop (6);
        midSlider.setBounds (area.removeFromTop (sliderRowHeight));
    }
}

} // namespace gallium::editor
