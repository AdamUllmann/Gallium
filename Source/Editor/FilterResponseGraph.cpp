#include "FilterResponseGraph.h"
#include "MacroLinkableSlider.h"
#include "NodeComponent.h"
#include "Skin.h"

#include <array>
#include <cmath>
#include <vector>

namespace gallium::editor
{

namespace
{
    constexpr float handleRadius = 3.5f;

    /** Settings along what a fast-moving input sweeps, evenly by ear for a frequency. */
    std::array<float, 9> across (const gallium::InputPort::Shown& s, float lowest, float highest)
    {
        const float lo = juce::jlimit (lowest, highest, s.low), hi = juce::jlimit (lowest, highest, s.high);
        std::array<float, 9> steps {};
        for (size_t i = 0; i < steps.size(); ++i)
            steps[i] = lo * std::pow (hi / lo, (float) i / (float) (steps.size() - 1));
        return steps;
    }

    bool isSweeping (const gallium::InputPort::Shown& s) noexcept
    {
        return s.low > 0.0f ? s.high > s.low * 1.06f : s.high > juce::jmax (0.0f, s.low); // a semitone or more
    }
}

FilterResponseGraph::FilterResponseGraph (gallium::FilterNode& filterNode, MacroLinkableSlider& cutoff, MacroLinkableSlider& resonance)
    : filter (filterNode), cutoffSlider (cutoff), resonanceSlider (resonance)
{
    startTimerHz (stillHz);
}

FilterResponseGraph::~FilterResponseGraph() { stopTimer(); }

float FilterResponseGraph::xFor (float hz) const noexcept
{
    return (float) getWidth() * std::log (juce::jlimit (minHz, maxHz, hz) / minHz) / std::log (maxHz / minHz);
}

float FilterResponseGraph::hzAt (float x) const noexcept
{
    return minHz * std::pow (maxHz / minHz, x / (float) juce::jmax (1, getWidth()));
}

float FilterResponseGraph::yFor (float db) const noexcept
{
    return (float) getHeight() * (1.0f - (juce::jlimit (minDb, maxDb, db) - minDb) / (maxDb - minDb));
}

float FilterResponseGraph::responseDb (float cutoff, float resonance, float hz) const noexcept
{
    return gallium::FilterNode::getResponseDb (shown.type, shown.slope, cutoff, resonance, shown.sampleRate, hz);
}

FilterResponseGraph::State FilterResponseGraph::read() const
{
    const double rate = filter.getSampleRate();
    return { filter.getType(), filter.getSlope(), filter.cutoffInput.getShown(), filter.resonanceInput.getShown(), rate > 0.0 ? rate : 44100.0 };
}

bool FilterResponseGraph::looksDifferent (const State& a, const State& b) const
{
    // Less than a third of a pixel of cutoff, or a tenth of a dB of peak, can't be seen.
    const auto apart = [this] (const gallium::InputPort::Shown& p, const gallium::InputPort::Shown& q, bool isCutoff)
    {
        const auto far = [this, isCutoff] (float x, float y)
        {
            return isCutoff ? std::abs (xFor (x) - xFor (y)) > 0.33f : std::abs (x - y) > 0.01f * std::abs (y);
        };
        return far (p.now, q.now) || far (p.low, q.low) || far (p.high, q.high);
    };
    return a.type != b.type || a.slope != b.slope || ! juce::exactlyEqual (a.sampleRate, b.sampleRate)
        || apart (a.cutoff, b.cutoff, true) || apart (a.resonance, b.resonance, false);
}

void FilterResponseGraph::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return; // not drawn: see NodeComponent::isHiddenInOverview()

    const auto now = read();
    if (looksDifferent (now, shown))
    {
        shown = now;
        rebuild();
        repaint();
        stillTicks = 0;
        if (getTimerInterval() > 1000 / movingHz)
            startTimerHz (movingHz); // smooth while it moves
    }
    else if (++stillTicks == movingHz)
    {
        startTimerHz (stillHz);
    }
}

void FilterResponseGraph::rebuild()
{
    curve.clear();
    band.clear();
    if (getWidth() <= 0 || getHeight() <= 0)
        return;

    const bool sweeping = isSweeping (shown.cutoff) || isSweeping (shown.resonance);
    const auto cutoffs = across (shown.cutoff, gallium::FilterNode::minCutoffHz, maxHz);
    const auto resonances = across (shown.resonance, gallium::FilterNode::minResonance, gallium::FilterNode::maxResonance);

    std::vector<juce::Point<float>> line, bandTop, bandFloor;
    const float cutoffX = xFor (shown.cutoff.now);

    // The average loudness across a sweep, and the most and least on the way.
    const auto responseAt = [&] (float hz, float& lowest, float& highest)
    {
        if (! sweeping)
            return lowest = highest = responseDb (shown.cutoff.now, shown.resonance.now, hz);

        float power = 0.0f;
        lowest = 200.0f;
        highest = -200.0f;
        for (size_t i = 0; i < cutoffs.size(); ++i)
        {
            const float each = responseDb (cutoffs[i], resonances[i], hz);
            lowest = juce::jmin (lowest, each);
            highest = juce::jmax (highest, each);
            power += std::pow (10.0f, each * 0.1f) / (float) cutoffs.size();
        }
        return 10.0f * std::log10 (juce::jmax (1.0e-12f, power));
    };

    const auto addPoint = [&] (float x)
    {
        float lowest = 0.0f, highest = 0.0f;
        line.push_back ({ x, yFor (responseAt (hzAt (x), lowest, highest)) });
        if (sweeping)
        {
            bandTop.push_back ({ x, yFor (highest) });
            bandFloor.push_back ({ x, yFor (lowest) });
        }
    };

    // Every couple of pixels, and right at the cutoff, where a sharp peak is.
    constexpr float step = 2.0f;
    for (float x = 0.0f; x < (float) getWidth() + step; x += step)
    {
        addPoint (juce::jmin (x, (float) getWidth()));
        if (! sweeping && cutoffX > x && cutoffX < x + step)
            addPoint (cutoffX);
    }

    curve.startNewSubPath (line.front());
    for (auto p : line)
        curve.lineTo (p);

    if (sweeping)
    {
        bandTop.insert (bandTop.end(), bandFloor.rbegin(), bandFloor.rend());
        band.startNewSubPath (bandTop.front());
        for (auto p : bandTop)
            band.lineTo (p);
        band.closeSubPath();
    }

    const float centre = sweeping ? cutoffs[cutoffs.size() / 2] : shown.cutoff.now;
    float lowest = 0.0f, highest = 0.0f;
    handle = getLocalBounds().toFloat().reduced (handleRadius + 1.0f).getConstrainedPoint ({ xFor (centre), yFor (responseAt (centre, lowest, highest)) });
}

void FilterResponseGraph::resized()
{
    shown = read();
    rebuild();
}

void FilterResponseGraph::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto& skin = gallium::skin::get();
    const auto& c = skin.colours;
    const float corner = juce::jmin (skin.shape.fieldCorner, 6.0f);
    gallium::skin::drawDisplayBackground (g, bounds, corner);

    // 100 Hz, 1 kHz, 10 kHz, and 0 dB: no change.
    g.setColour (c.displayGrid);
    for (const float hz : { 100.0f, 1000.0f, 10000.0f })
        g.drawVerticalLine (juce::roundToInt (xFor (hz)), bounds.getY() + 1.0f, bounds.getBottom() - 1.0f);
    g.setColour (c.displayGrid.interpolatedWith (c.displayText, 0.35f));
    g.drawHorizontalLine (juce::roundToInt (yFor (0.0f)), bounds.getX() + 1.0f, bounds.getRight() - 1.0f);

    if (! curve.isEmpty())
    {
        const juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (bounds.reduced (1.0f).toNearestInt());

        juce::Path fill (curve);
        fill.lineTo (bounds.getBottomRight());
        fill.lineTo (bounds.getBottomLeft());
        fill.closeSubPath();
        g.setGradientFill (juce::ColourGradient (c.trace.withMultipliedAlpha (0.3f), 0.0f, bounds.getY(),
                                                 c.trace.withMultipliedAlpha (0.02f), 0.0f, bounds.getBottom(), false));
        g.fillPath (fill);

        if (! band.isEmpty())
        {
            g.setColour (c.trace.withMultipliedAlpha (0.25f));
            g.fillPath (band);
        }

        g.setColour (c.trace);
        g.strokePath (curve, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    gallium::skin::drawGraphHandle (g, handle, handleRadius, canDrag(), hovered || dragging);
    gallium::skin::drawDisplayBorder (g, bounds, corner);
}

// -- The handle ----------------------------------------------------------------------

bool FilterResponseGraph::canDrag() const
{
    return cutoffSlider.canBeEdited() || resonanceSlider.canBeEdited();
}

bool FilterResponseGraph::hitTest (int x, int y)
{
    return dragging || (canDrag() && handle.getDistanceFrom ({ (float) x, (float) y }) < 10.0f);
}

void FilterResponseGraph::mouseEnter (const juce::MouseEvent&)
{
    hovered = true;
    setMouseCursor (juce::MouseCursor::UpDownLeftRightResizeCursor);
    repaint();
}

void FilterResponseGraph::mouseExit (const juce::MouseEvent&)
{
    hovered = false;
    repaint();
}

void FilterResponseGraph::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || ! canDrag())
        return;

    dragging = true;
    dragAnchor = e.position;
    dragWasFine = e.mods.isShiftDown();
    dragValue = { xFor (shown.cutoff.now), (float) resonanceSlider.valueToProportionOfLength (shown.resonance.now) };
}

void FilterResponseGraph::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;

    const auto target = [&]
    {
        const float scale = dragWasFine ? 0.1f : 1.0f;
        const auto moved = (e.position - dragAnchor) * scale;
        return juce::Point<float> (juce::jlimit (0.0f, (float) getWidth(), dragValue.x + moved.x),
                                   juce::jlimit (0.0f, 1.0f, dragValue.y - moved.y / (float) juce::jmax (1, getHeight())));
    }();

    if (e.mods.isShiftDown() != dragWasFine) // carry on from here, at the other speed
    {
        dragValue = target;
        dragAnchor = e.position;
        dragWasFine = ! dragWasFine;
    }

    const float hz = hzAt (target.x);
    const float digit = hz >= 1000.0f ? 10.0f : hz >= 100.0f ? 1.0f : 0.1f;
    cutoffSlider.externalDragTo (std::round (hz / digit) * digit); // no more digits than the mouse can mean
    resonanceSlider.externalDragTo (resonanceSlider.proportionOfLengthToValue (target.y));
    timerCallback(); // at once
}

void FilterResponseGraph::mouseUp (const juce::MouseEvent&)
{
    dragging = false;
    repaint();
}

void FilterResponseGraph::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;
    cutoffSlider.externalDragTo (gallium::FilterNode::defaultCutoffHz);
    resonanceSlider.externalDragTo (gallium::FilterNode::flatStageQ);
}

} // namespace gallium::editor
