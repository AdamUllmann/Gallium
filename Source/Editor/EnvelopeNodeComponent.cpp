#include "EnvelopeNodeComponent.h"
#include "NodeComponent.h"

#include "GalliumLookAndFeel.h"
#include "Skin.h"

#include <cmath>

namespace gallium::editor
{

// -- EnvelopeDisplay -------------------------------------------------------------------

EnvelopeDisplay::EnvelopeDisplay (gallium::EnvelopeNode& node, juce::Slider& attack, juce::Slider& decay,
                                  juce::Slider& sustain, juce::Slider& release)
    : envelope (node), attackSlider (attack), decaySlider (decay), sustainSlider (sustain), releaseSlider (release)
{
    fitView();
    startTimerHz (30);
}

EnvelopeDisplay::~EnvelopeDisplay()
{
    stopTimer();
}

namespace
{
    constexpr float handleRadius = 4.0f;
    constexpr float grabDistance = 9.0f;
    constexpr float labelHeight = 12.0f;
    constexpr float curvePixelsPerUnit = 60.0f; // dragging a curve handle this far bends it fully

    juce::String formatMs (double ms)
    {
        if (ms < 1000.0)
            return juce::String (ms, ms < 10.0 ? 1 : 0) + " ms";
        return juce::String (ms / 1000.0, ms < 10000.0 ? 2 : 1) + " s";
    }

    juce::String formatLevel (double level)
    {
        const auto db = juce::Decibels::gainToDecibels (level, -100.0);
        return juce::String (juce::roundToInt (level * 100.0)) + "% ("
             + (level <= 0.0 ? juce::String ("-inf") : juce::String (db, 1)) + " dB)";
    }

    /** A round grid step giving about 4 divisions of `span`. */
    double gridStep (double span)
    {
        const double raw = span / 4.0;
        const double base = std::pow (10.0, std::floor (std::log10 (juce::jmax (raw, 1.0e-3))));
        for (double m : { 1.0, 2.0, 2.5, 5.0, 10.0 })
            if (raw <= m * base)
                return m * base;
        return 10.0 * base;
    }
}

void EnvelopeDisplay::fitView()
{
    const double total = attackSlider.getValue() + decaySlider.getValue() + releaseSlider.getValue();
    const double wanted = juce::jmax (10.0, total * 1.04); // a little room past the end point
    const double step = gridStep (wanted);
    viewMs = std::ceil (wanted / step) * step;
}

juce::Rectangle<float> EnvelopeDisplay::plotArea() const
{
    return getLocalBounds().toFloat().reduced (8.0f, 8.0f).withTrimmedBottom (labelHeight);
}

float EnvelopeDisplay::xForMs (double ms) const
{
    const auto area = plotArea();
    return area.getX() + (float) (ms / viewMs) * area.getWidth();
}

float EnvelopeDisplay::yForLevel (float level) const
{
    const auto area = plotArea();
    return area.getBottom() - juce::jlimit (0.0f, 1.0f, level) * area.getHeight();
}

std::array<juce::Point<float>, 4> EnvelopeDisplay::cornerPoints() const
{
    const double a = attackSlider.getValue();
    const double d = decaySlider.getValue();
    const double r = releaseSlider.getValue();
    const float sustain = (float) sustainSlider.getValue();
    return { juce::Point<float> { xForMs (0.0), yForLevel (0.0f) },
             { xForMs (a), yForLevel (1.0f) },
             { xForMs (a + d), yForLevel (sustain) },
             { xForMs (a + d + r), yForLevel (0.0f) } };
}

juce::Point<float> EnvelopeDisplay::pointOnStage (int stage, float p) const
{
    using gallium::EnvelopeNode;
    const auto c = cornerPoints();
    const auto& from = c[(size_t) stage];
    const auto& to = c[(size_t) stage + 1];
    const bool rising = stage == 0;
    const float curve = stage == 0 ? envelope.attackCurve.load() : stage == 1 ? envelope.decayCurve.load() : envelope.releaseCurve.load();
    const float amount = EnvelopeNode::bend (p, EnvelopeNode::curveToBend (curve, rising));
    return { from.x + (to.x - from.x) * p, from.y + (to.y - from.y) * amount };
}

juce::Point<float> EnvelopeDisplay::handlePosition (Handle h) const
{
    const auto c = cornerPoints();
    switch (h)
    {
        case Handle::attack:       return c[1];
        case Handle::decay:        return c[2];
        case Handle::release:      return c[3];
        case Handle::attackCurve:  return pointOnStage (0, 0.5f);
        case Handle::decayCurve:   return pointOnStage (1, 0.5f);
        case Handle::releaseCurve: return pointOnStage (2, 0.5f);
        case Handle::none:
        default:                   return {};
    }
}

EnvelopeDisplay::Handle EnvelopeDisplay::handleAt (juce::Point<float> pos) const
{
    // Corner points win over curve handles when they overlap (a short stage).
    Handle best = Handle::none;
    float bestDistance = grabDistance;
    for (auto h : { Handle::attack, Handle::decay, Handle::release, Handle::attackCurve, Handle::decayCurve, Handle::releaseCurve })
    {
        const float d = handlePosition (h).getDistanceFrom (pos) + (h >= Handle::attackCurve ? 2.0f : 0.0f);
        if (d < bestDistance)
        {
            bestDistance = d;
            best = h;
        }
    }
    return best;
}

bool EnvelopeDisplay::isEditable (Handle h) const
{
    const auto settable = [] (const gallium::InputPort& port) { return port.mode.load() == gallium::InputSourceMode::constant; };
    switch (h)
    {
        case Handle::attack:  return settable (envelope.attackInput);
        case Handle::decay:   return settable (envelope.decayInput) || settable (envelope.sustainInput);
        case Handle::release: return settable (envelope.releaseInput);
        case Handle::attackCurve: case Handle::decayCurve: case Handle::releaseCurve: return true;
        case Handle::none:
        default: return false;
    }
}

float EnvelopeDisplay::curveFor (Handle h) const
{
    return h == Handle::attackCurve ? envelope.attackCurve.load()
         : h == Handle::decayCurve  ? envelope.decayCurve.load()
                                    : envelope.releaseCurve.load();
}

void EnvelopeDisplay::setCurve (Handle h, float value)
{
    value = juce::jlimit (-1.0f, 1.0f, value);
    if (h == Handle::attackCurve)      envelope.attackCurve = value;
    else if (h == Handle::decayCurve)  envelope.decayCurve = value;
    else                               envelope.releaseCurve = value;
    repaint();
}

juce::String EnvelopeDisplay::describe (Handle h) const
{
    const auto lockedNote = [] (const gallium::InputPort& port)
    {
        const auto mode = port.mode.load();
        return mode == gallium::InputSourceMode::constant ? juce::String()
             : mode == gallium::InputSourceMode::macro ? juce::String (" (macro)") : juce::String (" (wired)");
    };
    const auto curveText = [] (float c)
    {
        const int pct = juce::roundToInt (c * 100.0f);
        return pct == 0 ? juce::String ("straight") : (pct > 0 ? "+" : "") + juce::String (pct) + "%";
    };

    switch (h)
    {
        case Handle::attack:  return "Attack " + formatMs (attackSlider.getValue()) + lockedNote (envelope.attackInput);
        case Handle::decay:   return "Decay " + formatMs (decaySlider.getValue()) + lockedNote (envelope.decayInput)
                                   + "  Sustain " + formatLevel (sustainSlider.getValue()) + lockedNote (envelope.sustainInput);
        case Handle::release: return "Release " + formatMs (releaseSlider.getValue()) + lockedNote (envelope.releaseInput);
        case Handle::attackCurve:  return "Attack curve " + curveText (envelope.attackCurve.load());
        case Handle::decayCurve:   return "Decay curve " + curveText (envelope.decayCurve.load());
        case Handle::releaseCurve: return "Release curve " + curveText (envelope.releaseCurve.load());
        case Handle::none:
        default: return {};
    }
}

bool EnvelopeDisplay::hitTest (int x, int y)
{
    return dragging != Handle::none || handleAt ({ (float) x, (float) y }) != Handle::none;
}

void EnvelopeDisplay::mouseMove (const juce::MouseEvent& e)
{
    const auto h = handleAt (e.position);
    if (h != hovered)
    {
        hovered = h;
        repaint();
    }

    if (! isEditable (h))
        setMouseCursor (juce::MouseCursor::NormalCursor);
    else if (h == Handle::attack || h == Handle::release)
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    else if (h == Handle::decay)
        setMouseCursor (juce::MouseCursor::UpDownLeftRightResizeCursor);
    else
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

void EnvelopeDisplay::mouseExit (const juce::MouseEvent&)
{
    if (dragging == Handle::none && hovered != Handle::none)
    {
        hovered = Handle::none;
        repaint();
    }
}

void EnvelopeDisplay::mouseDown (const juce::MouseEvent& e)
{
    const auto h = handleAt (e.position);
    if (! isEditable (h))
        return;

    dragging = h;
    hovered = h;
    dragStartA = attackSlider.getValue();
    dragStartD = decaySlider.getValue();
    dragStartS = sustainSlider.getValue();
    dragStartR = releaseSlider.getValue();
    dragStartCurve = curveFor (h);
    grabOffset = handlePosition (h) - e.position;
    wasFine = false;
    fineAnchor = e.position;
    repaint();
}

void EnvelopeDisplay::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == Handle::none)
        return;

    const auto area = plotArea();
    const double maxMs = gallium::EnvelopeNode::maxTimeMs;

    // Shift: fine steps, a tenth of the mouse's movement from where Shift
    // went down. Otherwise the point follows the mouse exactly.
    const bool fine = e.mods.isShiftDown();
    if (fine != wasFine)
    {
        wasFine = fine;
        fineAnchor = e.position;
        dragStartA = attackSlider.getValue();
        dragStartD = decaySlider.getValue();
        dragStartS = sustainSlider.getValue();
        dragStartR = releaseSlider.getValue();
        dragStartCurve = curveFor (dragging);
    }

    const auto target = e.position + grabOffset;

    const auto msAt = [&] (float x) { return (double) (x - area.getX()) / juce::jmax (1.0f, area.getWidth()) * viewMs; };
    const auto levelAt = [&] (float y) { return (double) (area.getBottom() - y) / juce::jmax (1.0f, area.getHeight()); };
    const double msPerPixel = viewMs / juce::jmax (1.0f, area.getWidth());
    const auto delta = (e.position - fineAnchor) * 0.1f;
    const auto setTime = [] (juce::Slider& slider, double ms) { slider.setValue (juce::jlimit (0.0, (double) gallium::EnvelopeNode::maxTimeMs, ms), juce::sendNotificationSync); };
    const bool decaySettable = envelope.decayInput.mode.load() == gallium::InputSourceMode::constant;
    const bool sustainSettable = envelope.sustainInput.mode.load() == gallium::InputSourceMode::constant;

    switch (dragging)
    {
        case Handle::attack:
            setTime (attackSlider, fine ? dragStartA + delta.x * msPerPixel : msAt (target.x));
            break;
        case Handle::decay:
            if (decaySettable)
                setTime (decaySlider, fine ? dragStartD + delta.x * msPerPixel : msAt (target.x) - attackSlider.getValue());
            if (sustainSettable)
                sustainSlider.setValue (juce::jlimit (0.0, 1.0, fine ? dragStartS - delta.y / area.getHeight() : levelAt (target.y)),
                                        juce::sendNotificationSync);
            break;
        case Handle::release:
            setTime (releaseSlider, fine ? dragStartR + delta.x * msPerPixel
                                         : msAt (target.x) - attackSlider.getValue() - decaySlider.getValue());
            break;
        case Handle::attackCurve: case Handle::decayCurve: case Handle::releaseCurve:
            // Curves always move relative to where the drag (or Shift) began.
            setCurve (dragging, dragStartCurve - (e.position.y - fineAnchor.y) * (fine ? 0.1f : 1.0f) / curvePixelsPerUnit);
            break;
        case Handle::none:
        default:
            break;
    }

    // Dragged past the right edge: widen the scale (it settles again on
    // release), faster the further past it the mouse is, so a little past
    // the edge creeps on and far past it races.
    if (target.x > area.getRight() && viewMs < maxMs * 3.0)
    {
        const double overshoot = juce::jlimit (0.0, 1.0, (double) (target.x - area.getRight()) / juce::jmax (1.0f, area.getWidth()));
        viewMs = juce::jmin (maxMs * 3.0, viewMs * (1.0 + 0.01 + 0.2 * overshoot));
    }

    repaint();
}

void EnvelopeDisplay::mouseUp (const juce::MouseEvent&)
{
    dragging = Handle::none;
    fitView();
    repaint();
}

void EnvelopeDisplay::mouseDoubleClick (const juce::MouseEvent& e)
{
    using gallium::EnvelopeNode;
    const auto h = handleAt (e.position);
    if (! isEditable (h))
        return;

    switch (h)
    {
        case Handle::attack:  attackSlider.setValue (10.0, juce::sendNotificationSync); break;
        case Handle::decay:
            if (envelope.decayInput.mode.load() == gallium::InputSourceMode::constant)
                decaySlider.setValue (300.0, juce::sendNotificationSync);
            if (envelope.sustainInput.mode.load() == gallium::InputSourceMode::constant)
                sustainSlider.setValue (0.7, juce::sendNotificationSync);
            break;
        case Handle::release: releaseSlider.setValue (400.0, juce::sendNotificationSync); break;
        case Handle::attackCurve:  setCurve (h, EnvelopeNode::defaultAttackCurve); break;
        case Handle::decayCurve:   setCurve (h, EnvelopeNode::defaultDecayCurve); break;
        case Handle::releaseCurve: setCurve (h, EnvelopeNode::defaultReleaseCurve); break;
        case Handle::none:
        default: break;
    }
    fitView();
    repaint();
}

void EnvelopeDisplay::paint (juce::Graphics& g)
{
    using gallium::EnvelopeNode;
    const auto bounds = getLocalBounds().toFloat();
    const auto& skin = gallium::skin::get();
    const float corner = juce::jmin (skin.shape.fieldCorner, 6.0f);
    gallium::skin::drawDisplayBackground (g, bounds, corner);

    const auto area = plotArea();
    const auto c = cornerPoints();

    // Grid: time down the side, with labels under it; half level across.
    g.setFont (juce::FontOptions (9.5f));
    const double step = gridStep (viewMs);
    for (double t = 0.0; t <= viewMs + step * 0.01; t += step)
    {
        const float x = xForMs (t);
        g.setColour (skin.colours.textDim.withAlpha (0.18f));
        g.drawVerticalLine (juce::roundToInt (x), area.getY(), area.getBottom());
        if (t > 0.0)
        {
            g.setColour (skin.colours.textDim);
            g.drawText (formatMs (t), juce::Rectangle<float> (x - 40.0f, area.getBottom() + 1.0f, 40.0f, labelHeight),
                        juce::Justification::centredRight, false);
        }
    }
    g.setColour (skin.colours.textDim.withAlpha (0.12f));
    g.drawHorizontalLine (juce::roundToInt (yForLevel (0.5f)), area.getX(), area.getRight());

    // The curve, each stage on its own bend.
    juce::Path curve;
    curve.startNewSubPath (c[0]);
    for (int stage = 0; stage < 3; ++stage)
        for (int i = 1; i <= 32; ++i)
            curve.lineTo (pointOnStage (stage, (float) i / 32.0f));

    juce::Path fill (curve);
    fill.lineTo (c[3].x, area.getBottom());
    fill.lineTo (c[0].x, area.getBottom());
    fill.closeSubPath();
    g.setColour (skin.colours.trace.withMultipliedAlpha (0.15f));
    g.fillPath (fill);
    g.setColour (skin.colours.trace);
    g.strokePath (curve, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // The sustain level, dashed to the right.
    {
        juce::Path line;
        line.startNewSubPath (c[2]);
        line.lineTo (area.getRight(), c[2].y);
        juce::Path dashed;
        const float dashes[] = { 3.0f, 3.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, line, dashes, 2);
        g.setColour (skin.colours.trace.withAlpha (0.35f));
        g.fillPath (dashed);
    }

    // Handles: solid points, hollow curve handles.
    for (auto h : { Handle::attackCurve, Handle::decayCurve, Handle::releaseCurve, Handle::attack, Handle::decay, Handle::release })
    {
        const auto pos = handlePosition (h);
        const bool active = h == hovered || h == dragging;
        const bool editable = isEditable (h);
        const auto colour = editable ? skin.colours.thumb : skin.colours.textDim;
        const bool isCurve = h >= Handle::attackCurve;
        const float r = (isCurve ? 3.0f : handleRadius) + (active ? 1.5f : 0.0f);

        if (active)
        {
            g.setColour (skin.colours.accent.withAlpha (0.3f));
            g.fillEllipse (juce::Rectangle<float> (r * 2.0f + 8.0f, r * 2.0f + 8.0f).withCentre (pos));
        }
        g.setColour (colour);
        if (isCurve)
        {
            g.setColour (skin.colours.display);
            g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (pos));
            g.setColour (colour);
            g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (pos), 1.3f);
        }
        else
        {
            g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (pos));
        }
    }

    // Where it is now: a dot on the stage it's in.
    const auto stage = (EnvelopeNode::Stage) envelope.displayStage.load();
    if (stage != EnvelopeNode::Stage::idle)
    {
        const float level = juce::jlimit (0.0f, 1.0f, envelope.displayLevel.load());
        const float progress = envelope.displayProgress.load();
        float x = c[0].x;
        switch (stage)
        {
            case EnvelopeNode::Stage::attack:  x = c[0].x + (c[1].x - c[0].x) * progress; break;
            case EnvelopeNode::Stage::decay:   x = c[1].x + (c[2].x - c[1].x) * progress; break;
            case EnvelopeNode::Stage::sustain: x = c[2].x; break;
            case EnvelopeNode::Stage::release: x = c[2].x + (c[3].x - c[2].x) * progress; break;
            case EnvelopeNode::Stage::idle:
            default: break;
        }
        const auto dot = juce::Point<float> (x, yForLevel (level));
        g.setColour (skin.colours.playhead.withMultipliedAlpha (0.25f));
        g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre (dot));
        g.setColour (skin.colours.playhead);
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (dot));
    }

    // What's under the mouse (or being dragged), top right.
    const auto shown = dragging != Handle::none ? dragging : hovered;
    if (shown != Handle::none)
    {
        const auto text = describe (shown);
        g.setFont (juce::FontOptions (10.5f));
        // On the side away from the handle, so it never covers it.
        const auto pos = handlePosition (shown);
        const bool handleOnRight = pos.x > area.getCentreX();
        const bool handleNearTop = pos.y < area.getY() + 20.0f;
        const float w = juce::jmin (area.getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 10.0f);
        auto box = juce::Rectangle<float> (w, 14.0f);
        box.setX (handleOnRight ? area.getX() : area.getRight() - w);
        box.setY (handleNearTop && ! handleOnRight && pos.x > area.getRight() - w ? area.getCentreY() : area.getY() - 2.0f);
        g.setColour (skin.colours.display.withAlpha (0.85f));
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (skin.colours.text);
        g.drawText (text, box.reduced (4.0f, 0.0f), juce::Justification::centred, true);
    }

    gallium::skin::drawDisplayBorder (g, bounds, corner);
}

void EnvelopeDisplay::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return; // not drawn: see NodeComponent::isHiddenInOverview()

    const std::array<double, 7> settings { attackSlider.getValue(), decaySlider.getValue(),
                                           sustainSlider.getValue(), releaseSlider.getValue(),
                                           envelope.attackCurve.load(), envelope.decayCurve.load(), envelope.releaseCurve.load() };
    const int stage = envelope.displayStage.load();
    const float level = envelope.displayLevel.load();
    const float progress = envelope.displayProgress.load();

    if (settings != drawnSettings || stage != drawnStage
        || std::abs (level - drawnLevel) > 0.002f || std::abs (progress - drawnProgress) > 0.002f)
    {
        if (settings != drawnSettings && dragging == Handle::none)
            fitView(); // typed into a slider, or loaded: rescale

        drawnSettings = settings;
        drawnStage = stage;
        drawnLevel = level;
        drawnProgress = progress;
        repaint();
    }
}

// -- EnvelopeNodeComponent --------------------------------------------------------------

juce::NormalisableRange<double> EnvelopeNodeComponent::timeSliderRange()
{
    // Most envelope times are between 10 ms and 2 s, so 0 to 2 s gets the
    // first 85% of the slider and 2 s to 20 s the rest. Within 0 to 2 s,
    // equal ratios take equal travel (10 ms to 100 ms as much as 100 ms to
    // 1 s, about a third of the slider each), turning linear near 0 so the
    // slider still reaches 0 ms:
    //     ms = knee * ((mainTop / knee + 1)^(p / split) - 1)    p <= split
    //     ms = mainTop * (top / mainTop)^((p - split) / (1 - split))
    // Only where the slider reaches a value changes: the value saved is
    // milliseconds, as before.
    constexpr double knee = 5.0, mainTop = 2000.0, split = 0.85;
    const double top = (double) gallium::EnvelopeNode::maxTimeMs;
    const double mainLog = std::log (mainTop / knee + 1.0);
    const double upperLog = std::log (top / mainTop);

    return { 0.0, top,
             [=] (double, double, double p)
             {
                 p = juce::jlimit (0.0, 1.0, p);
                 return p <= split ? knee * std::expm1 (p / split * mainLog)
                                   : mainTop * std::exp ((p - split) / (1.0 - split) * upperLog);
             },
             [=] (double, double, double ms)
             {
                 ms = juce::jlimit (0.0, top, ms);
                 return ms <= mainTop ? split * std::log1p (ms / knee) / mainLog
                                      : split + (1.0 - split) * std::log (ms / mainTop) / upperLog;
             },
             [top] (double, double, double ms) { return juce::jlimit (0.0, top, std::round (ms * 10.0) / 10.0); } };
}

EnvelopeNodeComponent::EnvelopeNodeComponent (gallium::EnvelopeNode& envelopeNode, MacroLinkController& linkController)
    : NodeComponent (envelopeNode), envelope (envelopeNode),
      attackSlider (envelope.attackInput, linkController),
      decaySlider (envelope.decayInput, linkController),
      sustainSlider (envelope.sustainInput, linkController),
      releaseSlider (envelope.releaseInput, linkController),
      display (envelopeNode, attackSlider, decaySlider, sustainSlider, releaseSlider)
{
    nodeWidth = 260;

    addAndMakeVisible (display);


    setUpTimeSlider (attackSlider, envelope.attackInput, "Attack");
    setUpTimeSlider (decaySlider, envelope.decayInput, "Decay");
    setUpTimeSlider (releaseSlider, envelope.releaseInput, "Release");

    sustainSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    sustainSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 62, 20);
    setSliderCaption (sustainSlider, "Sustain");
    sustainSlider.setRange (0.0, 1.0, 0.001);
    sustainSlider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
    sustainSlider.valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("0123456789.-").getDoubleValue() / 100.0; };
    sustainSlider.setValue (envelope.sustainInput.constantValue.load(), juce::dontSendNotification);
    sustainSlider.onValueChange = [this] { envelope.sustainInput.constantValue = (float) sustainSlider.getValue(); };
    addAndMakeVisible (sustainSlider);

    restartToggle.setTooltip ("On: every new key restarts it. Off: it starts with the first key and runs until every key is up: one sweep for a whole chord.");
    restartToggle.setToggleState (envelope.restartOnEachNote.load(), juce::dontSendNotification);
    restartToggle.onClick = [this] { envelope.restartOnEachNote = restartToggle.getToggleState(); };
    addAndMakeVisible (restartToggle);

    updateSize();
}

void EnvelopeNodeComponent::setUpTimeSlider (MacroLinkableSlider& slider, gallium::InputPort& port, const juce::String& caption)
{
    slider.setSliderStyle (juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 62, 20);
    setSliderCaption (slider, caption);
    slider.setNormalisableRange (timeSliderRange());
    // Milliseconds up to a second, then seconds.
    slider.textFromValueFunction = [] (double ms)
    {
        return ms < 1000.0 ? juce::String (ms, ms < 10.0 ? 1 : 0) + " ms" : juce::String (ms / 1000.0, 2) + " s";
    };
    slider.valueFromTextFunction = [] (const juce::String& text)
    {
        const auto t = text.trim().toLowerCase();
        const double v = t.retainCharacters ("0123456789.-").getDoubleValue();
        return t.endsWith ("ms") || ! t.endsWith ("s") ? v : v * 1000.0;
    };
    slider.setValue (port.constantValue.load(), juce::dontSendNotification);
    slider.onValueChange = [&slider, &port] { port.constantValue = (float) slider.getValue(); };
    addAndMakeVisible (slider);
}

int EnvelopeNodeComponent::getExtraContentHeight() const
{
    return 6 + displayHeight + 6 // curve display
         + 4 * (sliderRowHeight + 6)
         + 26;
}

macrolinks::Target EnvelopeNodeComponent::getMacroTarget (int inputIndex)
{
    auto target = NodeComponent::getMacroTarget (inputIndex);
    if (&target.port == &envelope.gateInput)
        target.range = { 0.0f, 1.0f }; // off to on
    return target;
}

void EnvelopeNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);

    display.setBounds (area.removeFromTop (displayHeight));
    area.removeFromTop (6);

    for (auto* slider : { &attackSlider, &decaySlider, &sustainSlider, &releaseSlider })
    {
        slider->setBounds (area.removeFromTop (sliderRowHeight));
        area.removeFromTop (6);
    }
    restartToggle.setBounds (area.removeFromTop (24));
}

} // namespace gallium::editor
