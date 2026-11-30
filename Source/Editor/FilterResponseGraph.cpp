#include "FilterResponseGraph.h"
#include "Skin.h"

#include <cmath>

namespace gallium::editor
{

FilterResponseGraph::FilterResponseGraph (gallium::FilterNode& filterNode,
                                           juce::Slider& cutoffSliderToRead,
                                           juce::Slider& resonanceSliderToRead)
    : filter (filterNode), cutoffSlider (cutoffSliderToRead), resonanceSlider (resonanceSliderToRead)
{
    // Purely a display -- never wants mouse input itself, and shouldn't
    // steal a click from anything that might ever end up behind or
    // around it.
    setInterceptsMouseClicks (false, false);
    startTimerHz (20);
}

FilterResponseGraph::~FilterResponseGraph()
{
    stopTimer();
}

float FilterResponseGraph::frequencyToX (float hz, float width) noexcept
{
    const float logMin = std::log10 (minFreqHz);
    const float logMax = std::log10 (maxFreqHz);
    const float logHz = std::log10 (juce::jlimit (minFreqHz, maxFreqHz, hz));
    return width * (logHz - logMin) / (logMax - logMin);
}

void FilterResponseGraph::timerCallback()
{
    const auto type = filter.getType();
    const auto slope = filter.getSlope();
    const float cutoff = (float) cutoffSlider.getValue();
    const float resonance = (float) resonanceSlider.getValue();

    // Cheap epsilon comparison rather than exact equality -- these are
    // floats arriving via a couple of different paths (a dragged slider,
    // a macro's own live-tracking timer), so treating "close enough to be
    // the same setting" as unchanged is both correct and what avoids
    // rebuilding every single tick from harmless floating-point jitter.
    if (type == lastType && slope == lastSlope
        && std::abs (cutoff - lastCutoff) < 0.01f
        && std::abs (resonance - lastResonance) < 0.0001f)
        return; // nothing's actually changed since the last poll -- skip the recompute entirely

    lastType = type;
    lastSlope = slope;
    lastCutoff = cutoff;
    lastResonance = resonance;

    rebuildPath();
    repaint();
}

void FilterResponseGraph::rebuildPath()
{
    responsePath.clear();

    const auto bounds = getLocalBounds().toFloat();
    if (bounds.getWidth() <= 0.0f || bounds.getHeight() <= 0.0f)
        return;

    // Falls back to a reasonable assumed rate before this node has ever
    // been prepared at all (e.g. a freshly-added node, before the audio
    // engine's first rebuild) -- getSampleRate() would otherwise read
    // Node's own default of 44100.0 anyway, so this only matters in the
    // (currently impossible, but cheap to guard regardless) case of an
    // explicit zero.
    const double sampleRate = filter.getSampleRate() > 0.0 ? filter.getSampleRate() : 44100.0;

    const float logMin = std::log10 (minFreqHz);
    const float logMax = std::log10 (maxFreqHz);

    const auto dbToY = [&] (float db)
    {
        const float t = juce::jlimit (0.0f, 1.0f, (db - minDb) / (maxDb - minDb));
        return bounds.getBottom() - t * bounds.getHeight();
    };

    for (int i = 0; i < numPoints; ++i)
    {
        const float t = (float) i / (float) (numPoints - 1);
        const float hz = std::pow (10.0f, logMin + t * (logMax - logMin));

        const float db = gallium::FilterNode::computeMagnitudeResponseDb (
            lastType, lastSlope, lastCutoff, lastResonance, sampleRate, hz);

        const float x = bounds.getX() + frequencyToX (hz, bounds.getWidth());
        const float y = dbToY (db);

        if (i == 0)
            responsePath.startNewSubPath (x, y);
        else
            responsePath.lineTo (x, y);
    }
}

void FilterResponseGraph::resized()
{
    // Rebuilds against whatever lastType/lastSlope/lastCutoff/
    // lastResonance currently hold -- correct once the first timer tick
    // has run at least once; harmlessly approximate (clamped to
    // FilterNode::minCutoffHz by computeMagnitudeResponseDb() itself)
    // for the handful of milliseconds between construction and that
    // first tick, since nothing observes this component before it's
    // actually been laid out and painted at least once anyway.
    rebuildPath();
}

void FilterResponseGraph::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    const auto& skin = gallium::skin::get();
    const float corner = juce::jmin (skin.shape.fieldCorner, 6.0f);
    gallium::skin::drawDisplayBackground (g, bounds, corner);

    const auto dbToY = [&] (float db)
    {
        const float t = juce::jlimit (0.0f, 1.0f, (db - minDb) / (maxDb - minDb));
        return bounds.getBottom() - t * bounds.getHeight();
    };

    // 0dB reference -- the one gridline actually worth calling out, since
    // it's what "no change at this frequency" means.
    g.setColour (skin.colours.displayGrid.interpolatedWith (skin.colours.displayText, 0.35f));
    const float zeroY = dbToY (0.0f);
    g.drawHorizontalLine ((int) zeroY, bounds.getX(), bounds.getRight());

    // Cutoff marker -- a faint vertical line at the current Cutoff, so
    // it's clear which frequency the curve's own shape is centred on.
    const float cutoffX = bounds.getX() + frequencyToX (lastCutoff, bounds.getWidth());
    g.setColour (skin.colours.displayGrid);
    g.drawVerticalLine ((int) cutoffX, bounds.getY(), bounds.getBottom());

    // The curve, with a soft fill down to the floor beneath it.
    if (! responsePath.isEmpty())
    {
        const auto pathBounds = responsePath.getBounds();
        juce::Path fill (responsePath);
        fill.lineTo (pathBounds.getRight(), bounds.getBottom());
        fill.lineTo (pathBounds.getX(), bounds.getBottom());
        fill.closeSubPath();

        g.saveState();
        g.reduceClipRegion (bounds.reduced (1.0f).toNearestInt());
        g.setGradientFill (juce::ColourGradient (skin.colours.trace.withMultipliedAlpha (0.3f), 0.0f, bounds.getY(),
                                                 skin.colours.trace.withMultipliedAlpha (0.02f), 0.0f, bounds.getBottom(), false));
        g.fillPath (fill);
        g.restoreState();
    }

    g.setColour (skin.colours.trace);
    g.strokePath (responsePath, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    gallium::skin::drawDisplayBorder (g, bounds, corner);
}

} // namespace gallium::editor
