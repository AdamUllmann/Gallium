#include "ArpeggiatorNodeComponent.h"

#include "NodeGraphCanvas.h"
#include "Skin.h"
#include "../Graph/TempoSync.h"

#include <cmath>
#include <vector>

namespace gallium::editor
{

using gallium::ArpeggiatorNode;
using Shape = ArpeggiatorNode::Shape;
namespace TempoSync = gallium::TempoSync;

// -- ArpPatternView ------------------------------------------------------------------

ArpPatternView::ArpPatternView (ArpeggiatorNode& node) : arp (node)
{
    setTooltip ("Drag to draw: along a row for a long note, onto another row for a new one (Shift: a new one every step). "
                "Click a note to remove it, or drag it to change its length or row. "
                "The bars below are how hard each step plays; at the bottom, it's a rest.");
    startTimerHz (30);
}

ArpPatternView::~ArpPatternView()
{
    stopTimer();
}

juce::Rectangle<float> ArpPatternView::velocityArea() const
{
    return getLocalBounds().toFloat().reduced (4.0f, 4.0f).withTrimmedLeft (24.0f).removeFromBottom (30.0f);
}

juce::Rectangle<float> ArpPatternView::rowsArea() const
{
    return getLocalBounds().toFloat().reduced (4.0f, 4.0f).withTrimmedLeft (24.0f).withTrimmedBottom (36.0f);
}

float ArpPatternView::stepWidth() const
{
    return rowsArea().getWidth() / (float) arp.getSteps();
}

ArpPatternView::Cell ArpPatternView::cellAt (juce::Point<float> pos, bool clampToGrid) const
{
    const auto area = rowsArea();
    int step = (int) std::floor ((pos.x - area.getX()) / stepWidth());
    int row = (int) std::floor ((area.getBottom() - pos.y) / (area.getHeight() / (float) numRows));
    if (clampToGrid)
    {
        step = juce::jlimit (0, arp.getSteps() - 1, step);
        row = juce::jlimit (0, numRows - 1, row);
    }
    else if (! juce::isPositiveAndBelow (step, arp.getSteps()) || ! juce::isPositiveAndBelow (row, numRows))
    {
        return {};
    }
    return { step, row };
}

ArpPatternView::Pattern ArpPatternView::readPattern() const
{
    Pattern p {};
    for (int s = 0; s < maxSteps; ++s)
        for (int r = 0; r < numRows; ++r)
            p[(size_t) s][(size_t) r] = arp.getNote (s, r);
    return p;
}

void ArpPatternView::writePattern (const Pattern& p)
{
    for (int s = 0; s < maxSteps; ++s)
        for (int r = 0; r < numRows; ++r)
            if (arp.getNote (s, r) != p[(size_t) s][(size_t) r])
                arp.setNote (s, r, p[(size_t) s][(size_t) r]);
    repaint();
}

ArpPatternView::Pattern ArpPatternView::shownPattern (std::array<bool, maxSteps>& aboveTheTop) const
{
    aboveTheTop.fill (false);
    const auto shape = arp.getShape();
    if (shape == Shape::pattern)
        return readPattern();

    std::array<int, numRows> held {};
    const int numHeld = arp.getHeldNotes (held);
    const float octaves = arp.octavesInput.mode.load() == gallium::InputSourceMode::constant ? arp.octavesInput.constantValue.load() : 1.0f;
    const int count = (numHeld > 0 ? numHeld : 3) * juce::jlimit (1, ArpeggiatorNode::maxOctaves, juce::roundToInt (octaves));

    Pattern p {};
    auto position = arp.getShapePositionAtStart();
    for (int s = 0; s < arp.getSteps(); ++s)
    {
        if (arp.getStepVelocity (s) == 0)
            continue;
        const int row = shape == Shape::random ? ArpeggiatorNode::randomIndex (arp.getFirstLineShown() + s, count)
                                               : ArpeggiatorNode::shapeIndex (shape, position++, count);
        if (row < numRows)
            p[(size_t) s][(size_t) row] = 1;
        else
            aboveTheTop[(size_t) s] = true;
    }
    return p;
}

double ArpPatternView::densityNow() const
{
    const auto& port = arp.densityInput;
    if (port.mode.load() == gallium::InputSourceMode::constant)
        return port.constantValue.load();
    return arp.getLastDensity(); // as it was when it last ran
}

int ArpPatternView::noteCovering (const Pattern& p, Cell c)
{
    if (c.isValid())
        for (int s = c.step; s >= 0; --s)
            if (const int length = p[(size_t) s][(size_t) c.row]; length > 0)
                return s + length > c.step ? s : -1;
    return -1;
}

void ArpPatternView::putNote (Pattern& p, int step, int row, int length)
{
    // A note already here ends where this one starts, and any it runs over go.
    if (const int covering = noteCovering (p, { step, row }); covering >= 0 && covering < step)
        p[(size_t) covering][(size_t) row] = step - covering;
    for (int s = step; s < juce::jmin (maxSteps, step + length); ++s)
        p[(size_t) s][(size_t) row] = 0;
    p[(size_t) step][(size_t) row] = juce::jlimit (1, maxSteps - step, length);
}

void ArpPatternView::startPatternFromShape()
{
    if (arp.getShape() == Shape::pattern)
        return;

    std::array<bool, maxSteps> above;
    const auto shown = shownPattern (above);
    writePattern (shown);
    if (arp.octavesInput.mode.load() == gallium::InputSourceMode::constant)
        arp.octavesInput.constantValue = 1.0f; // they're drawn in now
    arp.setShape (Shape::pattern);
    if (onShapeChanged)
        onShapeChanged();
}

// -- Drawing on it --

void ArpPatternView::mouseMove (const juce::MouseEvent& e)
{
    const auto c = cellAt (e.position);
    if (c.step != hovered.step || c.row != hovered.row)
    {
        hovered = c;
        repaint();
    }
}

void ArpPatternView::mouseExit (const juce::MouseEvent&)
{
    hovered = {};
    repaint();
}

void ArpPatternView::mouseDown (const juce::MouseEvent& e)
{
    if (e.position.y >= velocityArea().getY() - 4.0f)
    {
        gesture = Gesture::velocity;
        lastVelocityPos = e.position;
        setVelocitiesTo (e.position);
        return;
    }

    const auto c = cellAt (e.position);
    if (! c.isValid())
        return;

    startPatternFromShape();
    before = readPattern();
    pressed = last = c;
    moved = false;
    everyStep = e.mods.isShiftDown();

    if (e.mods.isPopupMenu())
    {
        gesture = Gesture::erase;
        mouseDrag (e);
    }
    else if (const int start = noteCovering (before, c); start >= 0)
    {
        gesture = Gesture::adjust;
        grabbedStep = start;
        grabbedLength = before[(size_t) start][(size_t) c.row];
    }
    else
    {
        gesture = Gesture::draw;
        drawnRow.fill (-1);
        drawnRow[(size_t) c.step] = c.row;
        drawTo (c);
    }
}

void ArpPatternView::mouseDrag (const juce::MouseEvent& e)
{
    if (gesture == Gesture::velocity)
    {
        setVelocitiesTo (e.position);
        return;
    }
    if (gesture == Gesture::none)
        return;

    const auto c = cellAt (e.position, true);
    if (gesture == Gesture::erase)
    {
        auto p = readPattern();
        const int direction = c.step >= last.step ? 1 : -1;
        for (int s = last.step;; s += direction)
        {
            if (const int start = noteCovering (p, { s, c.row }); start >= 0)
                p[(size_t) start][(size_t) c.row] = 0;
            if (s == c.step)
                break;
        }
        last = c;
        writePattern (p);
        return;
    }

    if (gesture == Gesture::draw)
    {
        drawTo (c);
        return;
    }

    // Adjusting a note: its end follows the mouse, and so does its row.
    if (c.step == last.step && c.row == last.row)
        return;
    last = c;
    moved = true;
    auto p = before;
    p[(size_t) grabbedStep][(size_t) pressed.row] = 0;
    putNote (p, grabbedStep, c.row, juce::jlimit (1, arp.getSteps() - grabbedStep, grabbedLength + c.step - pressed.step));
    writePattern (p);
}

void ArpPatternView::mouseUp (const juce::MouseEvent&)
{
    if (gesture == Gesture::adjust && ! moved)
    {
        before[(size_t) grabbedStep][(size_t) pressed.row] = 0; // a click takes it out
        writePattern (before);
    }
    gesture = Gesture::none;
    repaint();
}

void ArpPatternView::drawTo (Cell c)
{
    // The line drawn runs from where the mouse went down to where it is: a
    // row for each step on the way, whichever it last crossed there.
    const int direction = c.step >= last.step ? 1 : -1;
    for (int s = last.step; s != c.step; s += direction)
    {
        const float along = (float) (s + direction - last.step) / (float) (c.step - last.step);
        drawnRow[(size_t) (s + direction)] = juce::roundToInt ((float) last.row + (float) (c.row - last.row) * along);
    }
    drawnRow[(size_t) c.step] = c.row;
    last = c;

    auto p = before;
    const int from = juce::jmin (pressed.step, c.step), to = juce::jmax (pressed.step, c.step);
    for (int s = from; s <= to;)
    {
        const int row = drawnRow[(size_t) s];
        int length = 1;
        while (! everyStep && s + length <= to && drawnRow[(size_t) (s + length)] == row)
            ++length;
        putNote (p, s, row, length);
        s += length;
    }
    writePattern (p);
}

void ArpPatternView::setVelocitiesTo (juce::Point<float> pos)
{
    const auto area = velocityArea();
    const auto stepAt = [&] (float x) { return juce::jlimit (0, arp.getSteps() - 1, (int) std::floor ((x - area.getX()) / stepWidth())); };
    const auto levelAt = [&] (float y) { return juce::jlimit (0.0f, 1.0f, (area.getBottom() - y) / area.getHeight()); };

    // Every step from the last position to this one, along the line between them.
    const int s0 = stepAt (lastVelocityPos.x), s1 = stepAt (pos.x);
    const float v0 = levelAt (lastVelocityPos.y), v1 = levelAt (pos.y);
    for (int s = juce::jmin (s0, s1); s <= juce::jmax (s0, s1); ++s)
    {
        const float t = s0 == s1 ? 1.0f : (float) (s - s0) / (float) (s1 - s0);
        arp.setStepVelocity (s, juce::roundToInt ((v0 + (v1 - v0) * t) * 100.0f));
    }
    lastVelocityPos = pos;
    repaint();
}

void ArpPatternView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.position.y < velocityArea().getY() - 4.0f)
        return;
    arp.setStepVelocity (juce::jlimit (0, arp.getSteps() - 1, (int) std::floor ((e.position.x - velocityArea().getX()) / stepWidth())), 100);
    gesture = Gesture::none; // the click's own drag doesn't take it back down
    repaint();
}

// -- What it shows --

juce::uint64 ArpPatternView::shownState() const
{
    juce::uint64 h = 1469598103934665603ull;
    const auto add = [&h] (juce::int64 v) { h = (h ^ (juce::uint64) v) * 1099511628211ull; };

    std::array<int, numRows> held {};
    const int numHeld = arp.getHeldNotes (held);
    for (int i = 0; i < numHeld; ++i)
        add (held[(size_t) i]);
    add (numHeld);
    add (arp.getSteps());
    add ((int) arp.getShape());
    add (arp.getCurrentStep());
    if (arp.getShape() == Shape::random)
        add (arp.getFirstLineShown());
    else if (arp.getShape() != Shape::pattern)
        add (arp.getShapePositionAtStart());
    add (juce::roundToInt (densityNow() * 1000.0));
    for (const auto* port : { &arp.gateInput, &arp.octavesInput, &arp.rateInput })
        add (juce::roundToInt (port->constantValue.load() * 1000.0f) + (int) port->mode.load());
    for (int s = 0; s < arp.getSteps(); ++s)
    {
        add (arp.getStepVelocity (s));
        for (int r = 0; r < numRows; ++r)
            add (arp.getNote (s, r));
    }
    return h;
}

void ArpPatternView::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return;
    if (const auto now = shownState(); now != lastState)
    {
        lastState = now;
        repaint();
    }
}

void ArpPatternView::paint (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    const auto& c = skin.colours;
    const auto bounds = getLocalBounds().toFloat();
    const float corner = juce::jmin (skin.shape.fieldCorner, 6.0f);
    gallium::skin::drawDisplayBackground (g, bounds, corner);

    const auto rows = rowsArea(), bars = velocityArea();
    const int steps = arp.getSteps();
    const float w = stepWidth(), h = rows.getHeight() / (float) numRows;
    const auto xOf = [&] (int step) { return rows.getX() + w * (float) step; };

    // The chord's notes down the side, or which note of it a row is.
    std::array<int, numRows> held {};
    const int numHeld = arp.getHeldNotes (held);
    g.setFont (juce::FontOptions (9.0f));
    for (int r = 0; r < numRows; ++r)
    {
        const auto line = juce::Rectangle<float> (rows.getX(), rows.getBottom() - h * (float) (r + 1), rows.getWidth(), h);
        const bool inChord = r < (numHeld > 0 ? numHeld : 3);
        if (inChord)
        {
            g.setColour (c.textDim.withAlpha (0.07f)); // the chord itself; the rest are its octaves
            g.fillRect (line);
        }
        g.setColour (c.displayText.withMultipliedAlpha (inChord ? 1.0f : 0.6f));
        const int note = numHeld > 0 ? ArpeggiatorNode::noteForRow (held.data(), numHeld, r) : -1;
        g.drawText (note >= 0 && note < 128 ? juce::MidiMessage::getMidiNoteName (note, true, true, 3) : juce::String (r + 1),
                    juce::Rectangle<float> (3.0f, line.getY(), 22.0f, h), juce::Justification::centredRight, false);
    }

    // The step playing, and lines between steps, stronger on each beat.
    const int playing = arp.getCurrentStep();
    if (juce::isPositiveAndBelow (playing, steps))
    {
        g.setColour (c.accent.withAlpha (0.16f));
        g.fillRect (juce::Rectangle<float> (xOf (playing), rows.getY(), w, bars.getBottom() - rows.getY()));
    }
    const double perBeat = 1.0 / ArpeggiatorNode::lengthForRate (arp.rateInput.constantValue.load());
    const int beat = perBeat >= 1.5 && std::abs (perBeat - std::round (perBeat)) < 0.01 ? juce::roundToInt (perBeat) : 4;
    for (int s = 0; s <= steps; ++s)
    {
        g.setColour (c.textDim.withAlpha (s % beat == 0 ? 0.4f : 0.14f));
        g.fillRect (juce::Rectangle<float> (xOf (s) - 0.5f, rows.getY(), 1.0f, rows.getHeight()));
    }
    g.setColour (c.textDim.withAlpha (0.14f));
    for (int r = 0; r <= numRows; ++r)
        g.fillRect (juce::Rectangle<float> (rows.getX(), rows.getBottom() - h * (float) r - 0.5f, rows.getWidth(), 1.0f));

    // The notes, as long as Gate holds them (what's left is faint), and as
    // bright as they're played hard. A shape's are outlines, until drawn on.
    std::array<bool, maxSteps> above;
    const auto pattern = shownPattern (above);
    const bool drawn = arp.getShape() == Shape::pattern;
    const bool gateSet = arp.gateInput.mode.load() == gallium::InputSourceMode::constant;
    const float gate = gateSet ? juce::jlimit (ArpeggiatorNode::minGate, 1.0f, arp.gateInput.constantValue.load()) : 1.0f;
    const float round = juce::jmin (3.0f, h * 0.3f);
    const double density = densityNow();
    for (int s = 0; s < steps; ++s)
    {
        const float level = (float) arp.getStepVelocity (s) / 100.0f;
        const bool plays = arp.playsAt (density, s); // else it's thinned out, or a rest
        for (int r = 0; r < numRows; ++r)
        {
            const int length = juce::jmin (pattern[(size_t) s][(size_t) r], steps - s);
            if (length <= 0)
                continue;
            const auto whole = juce::Rectangle<float> (xOf (s), rows.getBottom() - h * (float) (r + 1), w * (float) length, h).reduced (1.0f, 1.5f);
            const auto sounding = whole.withWidth (juce::jmax (juce::jmin (3.0f, whole.getWidth()), whole.getWidth() * gate));
            const bool now = plays && playing >= s && playing < s + length;
            const auto colour = now ? c.portMidi.interpolatedWith (c.text, 0.45f) : c.portMidi;
            const float strength = plays ? 0.35f + 0.65f * level : 0.12f;
            g.setColour (colour.withMultipliedAlpha (0.2f * strength));
            g.fillRoundedRectangle (whole, round);
            g.setColour (colour.withMultipliedAlpha (strength * (drawn || now ? 1.0f : 0.4f)));
            g.fillRoundedRectangle (sounding, round);
            if (! drawn)
            {
                g.setColour (colour.withMultipliedAlpha (strength));
                g.drawRoundedRectangle (sounding.reduced (0.5f), round, 1.0f);
            }
        }
        if (above[(size_t) s] && plays) // higher than there are rows for
        {
            g.setColour (c.portMidi.withMultipliedAlpha (0.7f));
            g.fillRect (juce::Rectangle<float> (xOf (s) + 1.0f, rows.getY(), w - 2.0f, 2.0f));
        }

        // Velocity.
        const auto slot = juce::Rectangle<float> (xOf (s), bars.getY(), w, bars.getHeight()).reduced (1.0f, 0.0f);
        g.setColour (c.textDim.withAlpha (0.1f));
        g.fillRect (slot);
        g.setColour (s == playing ? c.accent.interpolatedWith (c.text, 0.3f).withMultipliedAlpha (plays ? 1.0f : 0.5f)
                                  : c.accent.withMultipliedAlpha (plays || level <= 0.0f ? 0.75f : 0.25f));
        g.fillRect (slot.withTop (slot.getBottom() - juce::jmax (level > 0.0f ? 1.0f : 0.0f, slot.getHeight() * level)));
    }

    if (gesture == Gesture::velocity)
    {
        // How hard the step under the mouse is, just above its bar.
        const int step = juce::jlimit (0, steps - 1, (int) std::floor ((lastVelocityPos.x - bars.getX()) / w));
        const auto label = juce::Rectangle<float> (30.0f, 12.0f)
                               .withCentre ({ xOf (step) + w * 0.5f, bars.getY() - 8.0f })
                               .constrainedWithin (rows.withBottom (bars.getY()));
        g.setColour (c.display);
        g.fillRoundedRectangle (label, 3.0f);
        g.setColour (c.text);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (juce::String (arp.getStepVelocity (step)) + "%", label, juce::Justification::centred, false);
    }

    if (hovered.isValid() && gesture == Gesture::none)
    {
        g.setColour (c.text.withAlpha (0.35f));
        g.drawRoundedRectangle (juce::Rectangle<float> (xOf (hovered.step), rows.getBottom() - h * (float) (hovered.row + 1), w, h).reduced (0.5f), round, 1.0f);
    }

    gallium::skin::drawDisplayBorder (g, bounds, corner);
}

// -- ArpeggiatorNodeComponent ------------------------------------------------------------

ArpeggiatorNodeComponent::ArpeggiatorNodeComponent (ArpeggiatorNode& arpNode, MacroLinkController& linkController)
    : NodeComponent (arpNode), arp (arpNode), pattern (arpNode),
      rateSlider (arp.rateInput, linkController),
      gateSlider (arp.gateInput, linkController),
      swingSlider (arp.swingInput, linkController),
      octavesSlider (arp.octavesInput, linkController),
      densitySlider (arp.densityInput, linkController)
{
    nodeWidth = 340;

    // Item ids are the Shape values plus one.
    for (int i = 0; i < ArpeggiatorNode::numShapes; ++i)
    {
        if ((Shape) i == Shape::pattern)
            shapeBox.addSeparator();
        shapeBox.addItem (ArpeggiatorNode::shapeName ((Shape) i), i + 1);
    }
    shapeBox.setTooltip ("The order it plays the chord in. Draw on the grid to make your own, starting from the one shown.");
    shapeBox.onChange = [this]
    {
        const int id = shapeBox.getSelectedId();
        if (id <= 0 || id - 1 == (int) arp.getShape())
            return;
        if (id - 1 == (int) Shape::pattern && ! arp.hasPattern())
            pattern.startPatternFromShape(); // nothing drawn yet: the shape just left, to change
        else
            arp.setShape ((Shape) (id - 1));
        showShape();
    };
    addAndMakeVisible (shapeBox);

    clearButton.setTooltip ("Take every note out of the pattern");
    clearButton.onClick = [this] { arp.clearPattern(); pattern.repaint(); };
    addChildComponent (clearButton);

    const auto setUpSlider = [this] (juce::Slider& slider, const juce::String& caption, const juce::String& tooltip, int boxWidth)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, boxWidth, 20);
        setSliderCaption (slider, caption);
        slider.setTooltip (tooltip);
        addAndMakeVisible (slider);
    };

    setUpSlider (stepsSlider, "Steps", "How many steps before the pattern starts over. An odd number drifts against the bar.", 40);
    stepsSlider.setRange (1.0, (double) ArpeggiatorNode::maxSteps, 1.0);
    stepsSlider.setValue (arp.getSteps(), juce::dontSendNotification);
    stepsSlider.setDoubleClickReturnValue (true, 16.0);
    stepsSlider.onValueChange = [this] { arp.setSteps ((int) stepsSlider.getValue()); };

    valuesToggle.onClick = [this]
    {
        arp.showValues = valuesToggle.getToggleState();
        updateSize();
        if (auto* parent = getParentComponent())
            parent->repaint(); // cables move with the outputs
    };
    addAndMakeVisible (valuesToggle);

    pattern.onShapeChanged = [this] { showShape(); };
    addAndMakeVisible (pattern);

    // -- Rate --
    setUpSlider (rateSlider, "Rate", "How long each step is. You can also type any length into the box, like 5/16.", 52);
    rateSlider.textFromValueFunction = [this] (double v)
    {
        // Driven by a macro or a cable it's only ever one of the lengths switched on.
        const bool byHand = arp.rateInput.mode.load() == gallium::InputSourceMode::constant;
        return TempoSync::nameOfLength (ArpeggiatorNode::lengthForRate (byHand ? v : nearestStepRate (v)));
    };
    rateSlider.valueFromTextFunction = [this] (const juce::String& text)
    {
        const double length = TempoSync::lengthFromText (text);
        if (length <= 0.0)
            return rateSlider.getValue(); // not a length: leave it unchanged
        typedRate = ArpeggiatorNode::rateForLength (length);
        return typedRate;
    };
    rateSlider.onValueChange = [this] { rateChanged(); };
    rateSlider.getProperties().set ("fillFrom", -100.0); // from the slow end: 0 is only a whole note

    const auto setUpSyncButton = [this] (juce::TextButton& button, std::atomic<bool>& family)
    {
        button.setClickingTogglesState (true);
        button.setToggleState (family.load(), juce::dontSendNotification);
        button.onClick = [this, &button, &family]
        {
            // Never all three off: there'd be no note lengths to pick.
            if (! syncStraightButton.getToggleState() && ! syncTripletButton.getToggleState() && ! syncDottedButton.getToggleState())
                button.setToggleState (true, juce::dontSendNotification);
            family = button.getToggleState();
            updateRateRange();
        };
        addAndMakeVisible (button);
    };
    setUpSyncButton (syncStraightButton, arp.syncStraight);
    setUpSyncButton (syncTripletButton, arp.syncTriplet);
    setUpSyncButton (syncDottedButton, arp.syncDotted);

    // -- The rest --
    const auto percentText = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
    const auto percentValue = [] (const juce::String& text) { return text.retainCharacters ("0123456789.-").getDoubleValue() / 100.0; };

    setUpSlider (gateSlider, "Gate", "How much of its length each note is held for. At 100% it lasts until the next; past that, they overlap.", 46);
    gateSlider.setRange ((double) ArpeggiatorNode::minGate, (double) ArpeggiatorNode::maxGate, 0.01);
    gateSlider.textFromValueFunction = percentText;
    gateSlider.valueFromTextFunction = percentValue;
    gateSlider.setValue (arp.gateInput.constantValue.load(), juce::dontSendNotification);
    gateSlider.setDoubleClickReturnValue (true, 0.8);
    gateSlider.onValueChange = [this] { arp.gateInput.constantValue = (float) gateSlider.getValue(); };

    setUpSlider (swingSlider, "Swing", "Plays every second step late, by up to half a step. 67% is a triplet feel.", 46);
    swingSlider.setRange (0.0, 1.0, 0.01);
    swingSlider.textFromValueFunction = percentText;
    swingSlider.valueFromTextFunction = percentValue;
    swingSlider.setValue (arp.swingInput.constantValue.load(), juce::dontSendNotification);
    swingSlider.setDoubleClickReturnValue (true, 0.0);
    swingSlider.onValueChange = [this] { arp.swingInput.constantValue = (float) swingSlider.getValue(); };

    setUpSlider (octavesSlider, "Octaves", "How many octaves it climbs. A pattern goes up one each time round, then starts over.", 46);
    octavesSlider.setRange (1.0, (double) ArpeggiatorNode::maxOctaves, 1.0);
    octavesSlider.setValue (arp.octavesInput.constantValue.load(), juce::dontSendNotification);
    octavesSlider.setDoubleClickReturnValue (true, 1.0);
    octavesSlider.onValueChange = [this] { arp.octavesInput.constantValue = (float) octavesSlider.getValue(); };

    setUpSlider (densitySlider, "Density", "How many of the steps play. Turned down, the ones with the shortest bars drop out first, then the ones furthest off the beat.", 46);
    densitySlider.setRange (0.0, 1.0, 0.01);
    densitySlider.textFromValueFunction = percentText;
    densitySlider.valueFromTextFunction = percentValue;
    densitySlider.setValue (arp.densityInput.constantValue.load(), juce::dontSendNotification);
    densitySlider.setDoubleClickReturnValue (true, 1.0);
    densitySlider.onValueChange = [this] { arp.densityInput.constantValue = (float) densitySlider.getValue(); };

    restartToggle.setTooltip ("On: each new chord starts from the first step. Off: the pattern follows the song, wherever the chord comes in.");
    restartToggle.setToggleState (arp.restartOnChord.load(), juce::dontSendNotification);
    restartToggle.onClick = [this] { arp.restartOnChord = restartToggle.getToggleState(); };
    addAndMakeVisible (restartToggle);

    for (auto* s : { &gateSlider, &swingSlider, &octavesSlider, &densitySlider })
        s->updateText();
    updateRateRange();
    showShape();
    updateValuesToggle();
    watch.startTimerHz (10);
    updateSize();
}

void ArpeggiatorNodeComponent::showShape()
{
    shapeBox.setSelectedId ((int) arp.getShape() + 1, juce::dontSendNotification);
    octavesSlider.setValue (arp.octavesInput.constantValue.load(), juce::dontSendNotification);
    clearButton.setVisible (arp.getShape() == Shape::pattern);
    pattern.repaint();
    resized();
}

double ArpeggiatorNodeComponent::nearestStepRate (double rate) const
{
    double lengths[TempoSync::maxCandidates];
    const int count = TempoSync::collectLengthsInQuarterNotes (arp.syncStraight.load(), arp.syncTriplet.load(), arp.syncDotted.load(), lengths);
    return ArpeggiatorNode::rateForLength (TempoSync::snapToNearest (ArpeggiatorNode::lengthForRate (rate), lengths, count));
}

void ArpeggiatorNodeComponent::updateRateRange()
{
    // The slowest and fastest of the lengths switched on, end to end.
    rateSlider.setRange (nearestStepRate (-10.0), nearestStepRate (20.0), 0.0);

    double rate = arp.rateInput.constantValue.load();
    if (! TempoSync::isOwnLength (ArpeggiatorNode::lengthForRate (rate))) // a length of its own stays as it is
        rate = nearestStepRate (rate);
    arp.rateInput.constantValue = (float) rate;
    rateSlider.setValue (rate, juce::dontSendNotification);
    rateSlider.updateText();
}

void ArpeggiatorNodeComponent::rateChanged()
{
    double rate = rateSlider.getValue();
    if (std::abs (rate - typedRate) > 1.0e-6)
        rate = nearestStepRate (rate); // dragged: one of the steps
    typedRate = -100.0;
    arp.rateInput.constantValue = (float) rate;
    rateSlider.setValue (rate, juce::dontSendNotification);
}

int ArpeggiatorNodeComponent::getVisibleOutputCount() const
{
    return arp.showValues || valueWired ? (int) arp.outputs.size() : 1;
}

void ArpeggiatorNodeComponent::updateValuesToggle()
{
    // Does any output but the first, MIDI, feed something? Then they stay
    // shown, so no cable is left hanging. (As on a MIDI In.)
    const int shownBefore = getVisibleOutputCount();
    valueWired = false;
    if (auto* canvas = dynamic_cast<NodeGraphCanvas*> (getParentComponent()))
        for (auto& n : canvas->getGraph().getNodes())
            for (auto& in : n->inputs)
                valueWired = valueWired || (in->mode.load() == gallium::InputSourceMode::connection
                                            && in->sourceNode.load() == &arp && in->sourceOutputIndex.load() > 0);

    valuesToggle.setEnabled (! valueWired);
    valuesToggle.setToggleState (arp.showValues || valueWired, juce::dontSendNotification);
    valuesToggle.setTooltip (valueWired ? "Shown while a value is wired to something"
                                        : "Show the pitch, gate, velocity and number of the note playing as outputs, to wire into anything");
    if (getVisibleOutputCount() != shownBefore)
    {
        updateSize();
        if (auto* parent = getParentComponent())
            parent->repaint();
    }
}

int ArpeggiatorNodeComponent::getExtraContentHeight() const
{
    return 6 + ArpPatternView::preferredHeight + 6
         + 3 * (sliderRowHeight + 6) // Rate; Gate and Swing; Octaves and Density
         + 4;
}

void ArpeggiatorNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    // Beside the sockets, clear of their names.
    auto middle = getPortRowArea (0).withHeight (6 * getPortRowArea (0).getHeight()).withTrimmedLeft (76).withTrimmedRight (72);
    auto shapeRow = middle.removeFromTop (22);
    if (clearButton.isVisible())
    {
        clearButton.setBounds (shapeRow.removeFromRight (50));
        shapeRow.removeFromRight (6);
    }
    shapeBox.setBounds (shapeRow);
    middle.removeFromTop (6);
    stepsSlider.setBounds (middle.removeFromTop (sliderRowHeight));
    middle.removeFromTop (6);
    restartToggle.setBounds (middle.removeFromTop (22));
    valuesToggle.setBounds (middle.removeFromTop (22));

    area.reduce (8, 0);
    area.removeFromTop (6);
    pattern.setBounds (area.removeFromTop (ArpPatternView::preferredHeight));
    area.removeFromTop (6);

    auto rateRow = area.removeFromTop (sliderRowHeight);
    auto families = rateRow.removeFromRight (126).withTrimmedTop (sliderCaptionHeight);
    for (auto* button : { &syncStraightButton, &syncTripletButton, &syncDottedButton })
        button->setBounds (families.removeFromLeft (42).reduced (2, 0));
    rateRow.removeFromRight (6);
    rateSlider.setBounds (rateRow);
    area.removeFromTop (6);

    const auto halves = [&area]
    {
        auto left = area.removeFromTop (sliderRowHeight);
        area.removeFromTop (6);
        auto right = left.removeFromRight (left.getWidth() / 2 - 5);
        left.removeFromRight (10);
        return std::pair (left, right);
    };
    const auto [gateArea, swingArea] = halves();
    gateSlider.setBounds (gateArea);
    swingSlider.setBounds (swingArea);
    const auto [octavesArea, densityArea] = halves();
    octavesSlider.setBounds (octavesArea);
    densitySlider.setBounds (densityArea);
}

} // namespace gallium::editor
