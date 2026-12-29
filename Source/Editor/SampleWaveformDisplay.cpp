#include "SampleWaveformDisplay.h"
#include "NodeComponent.h"
#include "Skin.h"

#include <cmath>

namespace gallium::editor
{

SampleWaveformDisplay::SampleWaveformDisplay (gallium::SamplerNode& samplerNode,
                                               MacroLinkableSlider& startSliderToUse,
                                               MacroLinkableSlider& endSliderToUse)
    : sampler (samplerNode), startSlider (startSliderToUse), endSlider (endSliderToUse)
{
    // Only the markers take the mouse -- see hitTest().
    setInterceptsMouseClicks (true, false);
    setTooltip ("Drag a marker to move Start or End, or the playhead to jump to another spot");
    timerRate = 20;
    startTimerHz (timerRate);
}

SampleWaveformDisplay::~SampleWaveformDisplay()
{
    stopTimer();
    if (dragging == Marker::playhead)
        sampler.holdPlayheads (false); // closed mid-drag: don't leave the sound held
}

void SampleWaveformDisplay::refreshSample()
{
    rebuildSummary();
    repaint();
}

void SampleWaveformDisplay::rebuildSummary()
{
    summary.clear();

    const int width = getWidth();
    if (width <= 0)
        return; // not laid out yet -- resized(), once it actually runs, calls this again

    auto sample = sampler.getCurrentSample();
    summaryOf = sample.get();
    if (sample == nullptr || sample->numFrames <= 0)
        return; // nothing loaded -- paint() shows a placeholder instead

    summary.resize ((size_t) width, { 0.0f, 0.0f });

    const auto& buffer = sample->buffer;
    const int numFrames = sample->numFrames;
    const int numChannels = sample->numChannels;

    for (int x = 0; x < width; ++x)
    {
        // Each pixel column covers an equal share of the file's own
        // frames -- the last column picks up any remainder so every
        // frame is accounted for exactly once across the whole width.
        const int64_t frameStart = (int64_t) x * numFrames / width;
        const int64_t frameEndExclusive = juce::jmax (frameStart + 1, (int64_t) (x + 1) * numFrames / width);

        float columnMin = 0.0f;
        float columnMax = 0.0f;

        // Min/max across *every* channel, not an average -- for a
        // crop-decision overview, the loudest content on either channel
        // is what actually matters (where does the audio start/end),
        // not a blended, potentially-cancelled-out middle ground.
        for (int64_t f = frameStart; f < frameEndExclusive && f < numFrames; ++f)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float v = buffer.getSample (ch, (int) f);
                columnMin = juce::jmin (columnMin, v);
                columnMax = juce::jmax (columnMax, v);
            }
        }

        summary[(size_t) x] = { columnMin, columnMax };
    }

    // A recording is drawn at one size however loud it is, as in Keep that: one
    // Oscillator by itself is quiet, and would be a thin line. A file is drawn as
    // loud as it is.
    if (sample->recording)
    {
        float loudest = 0.02f;
        for (const auto& [low, high] : summary)
            loudest = juce::jmax (loudest, -low, high);
        const float scale = 0.85f / loudest;
        for (auto& [low, high] : summary)
        {
            low *= scale;
            high *= scale;
        }
    }
}

void SampleWaveformDisplay::resized()
{
    // See rebuildSummary()'s own comment on why this also runs from
    // here, not just refreshSample() -- this component might not have a
    // real width yet the first time a file loads (e.g. a saved patch
    // restoring one before the editor's own first layout pass has run
    // at all), and this is what catches that once it does.
    rebuildSummary();
}

bool SampleWaveformDisplay::updatePlayheads()
{
    std::vector<float> now;
    if (! summary.empty())
        for (const auto& p : sampler.playheads)
            if (const float v = p.load (std::memory_order_relaxed); v >= 0.0f)
                now.push_back (v);

    if (dragging == Marker::playhead && now.empty())
    {
        // The sound stopped (or the sample changed) while held: let go.
        sampler.holdPlayheads (false);
        dragging = Marker::none;
    }

    // Compared against where they were last drawn, not the last tick: a
    // slow playhead moves less than a pixel a tick, and must still be
    // redrawn once it has moved a pixel in all. `playheads` only changes
    // together with a full repaint, so anything else that repaints part of
    // this (a lit cable passing behind the node) draws them in the same place.
    // Half a pixel on screen, whatever the zoom.
    const float scale = juce::jmax (0.1f, juce::Component::getApproximateScaleFactorForComponent (this));
    bool changed = now.size() != playheads.size();
    for (size_t i = 0; ! changed && i < now.size(); ++i)
        changed = std::abs (now[i] - playheads[i]) * (float) getWidth() * scale >= 0.5f;

    if (changed)
        playheads = std::move (now);
    return changed;
}

void SampleWaveformDisplay::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return; // not drawn: see NodeComponent::isHiddenInOverview()

    if (sampler.getCurrentSample().get() != summaryOf)
        refreshSample();

    // Smooth while a playhead moves, relaxed otherwise.
    const bool moving = updatePlayheads();
    const int wantedRate = playheads.empty() ? 20 : 60;
    if (wantedRate != timerRate)
    {
        timerRate = wantedRate;
        startTimerHz (timerRate);
    }
    if (moving)
        repaint();

    const float start = (float) startSlider.getValue();
    const float end = (float) endSlider.getValue();

    // Cheap epsilon comparison, same reasoning as FilterResponseGraph's
    // own -- these arrive via a couple of different paths (a dragged
    // slider, a macro's own live-tracking timer), so "close enough to
    // be the same crop" is both correct and what avoids repainting
    // every tick from harmless floating-point jitter.
    if (std::abs (start - lastDrawnStart) < 0.0005f && std::abs (end - lastDrawnEnd) < 0.0005f)
        return;

    lastDrawnStart = start;
    lastDrawnEnd = end;
    repaint();
}

void SampleWaveformDisplay::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    const auto& skin = gallium::skin::get();
    const float corner = juce::jmin (skin.shape.fieldCorner, 6.0f);
    gallium::skin::drawDisplayBackground (g, bounds, corner);

    if (summary.empty())
    {
        g.setColour (skin.colours.displayText);
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText ("No waveform", bounds, juce::Justification::centred);
        return;
    }

    const float midY = bounds.getCentreY();
    const float halfHeight = juce::jmax (1.0f, bounds.getHeight() * 0.5f - 2.0f);

    // A single filled shape: the top edge walks left-to-right along each
    // column's own max, the bottom edge walks back right-to-left along
    // each column's own min, closing into one path -- cheaper to fill
    // once than stroke two separate lines, and reads as a solid,
    // conventional waveform silhouette rather than two thin traces.
    juce::Path waveformPath;
    const int width = (int) summary.size();

    for (int x = 0; x < width; ++x)
    {
        const float topY = midY - summary[(size_t) x].second * halfHeight;
        if (x == 0)
            waveformPath.startNewSubPath (bounds.getX() + (float) x, topY);
        else
            waveformPath.lineTo (bounds.getX() + (float) x, topY);
    }
    for (int x = width; x-- > 0; )
    {
        const float bottomY = midY - summary[(size_t) x].first * halfHeight;
        waveformPath.lineTo (bounds.getX() + (float) x, bottomY);
    }
    waveformPath.closeSubPath();

    g.setColour (skin.colours.trace);
    g.fillPath (waveformPath);

    // Crop lines + dimming outside [Start, End] -- see this class's own
    // header comment on why these read through the sliders rather than
    // SamplerNode's InputPorts directly.
    const float startFrac = juce::jlimit (0.0f, 1.0f, (float) startSlider.getValue());
    const float endFrac = juce::jlimit (0.0f, 1.0f, (float) endSlider.getValue());
    const float startX = bounds.getX() + startFrac * bounds.getWidth();
    const float endX = bounds.getX() + endFrac * bounds.getWidth();

    g.setColour (skin.colours.display.withMultipliedAlpha (0.7f));
    if (startX > bounds.getX())
        g.fillRect (juce::Rectangle<float> (bounds.getX(), bounds.getY(), startX - bounds.getX(), bounds.getHeight()));
    if (endX < bounds.getRight())
        g.fillRect (juce::Rectangle<float> (endX, bounds.getY(), bounds.getRight() - endX, bounds.getHeight()));

    // Crop markers: a line with a tab at the top -- in the macro's colour
    // while one drives it (with its range as a band along the bottom),
    // wider while hovered or dragged, faded while a cable or MIDI drives it.
    for (const auto m : { Marker::start, Marker::end })
    {
        auto& slider = sliderFor (m);
        const float x = m == Marker::start ? startX : endX;
        const bool active = dragging == m || (dragging == Marker::none && (hovered == m || hovered == Marker::both));

        float rangeMin = 0.0f, rangeMax = 0.0f;
        const auto* macro = slider.getAttachedMacro (rangeMin, rangeMax);
        auto colour = macro != nullptr ? macro->colour : skin.colours.traceAlt;
        if (! slider.canBeEdited())
            colour = colour.withMultipliedAlpha (0.55f);

        if (macro != nullptr)
        {
            const float x1 = xFor (juce::jmin (rangeMin, rangeMax)), x2 = xFor (juce::jmax (rangeMin, rangeMax));
            g.setColour (colour.withMultipliedAlpha (0.5f));
            g.fillRoundedRectangle (x1, bounds.getBottom() - 4.0f, juce::jmax (2.0f, x2 - x1), 3.0f, 1.5f);
        }

        if (active)
        {
            g.setColour (colour.withMultipliedAlpha (0.16f));
            g.fillRect (juce::Rectangle<float> (x - 5.0f, bounds.getY(), 10.0f, bounds.getHeight()));
        }

        g.setColour (colour);
        g.fillRect (juce::Rectangle<float> (x - (active ? 1.0f : 0.5f), bounds.getY(), active ? 2.0f : 1.0f, bounds.getHeight()));
        const float tabW = active ? 9.0f : 6.0f, tabH = active ? 6.0f : 4.0f;
        g.fillRoundedRectangle (juce::jlimit (bounds.getX(), bounds.getRight() - tabW, x - tabW * 0.5f), bounds.getY() + 1.0f, tabW, tabH, 1.5f);
    }

    // Playheads: a line with a small triangle at the bottom (the markers'
    // tabs are at the top). A grabbed one is drawn where it's being dragged.
    if (! playheads.empty())
    {
        const bool grabbed = dragging == Marker::playhead;
        const bool active = grabbed || (dragging == Marker::none && hovered == Marker::playhead);
        const auto colour = skin.colours.playhead;

        std::vector<float> xs;
        if (grabbed)
            xs.push_back (xFor (heldPlayheadValue));
        else
            for (const float v : playheads)
                xs.push_back (xFor (v));

        for (const float x : xs)
        {
            if (active)
            {
                g.setColour (colour.withMultipliedAlpha (0.14f));
                g.fillRect (juce::Rectangle<float> (x - 5.0f, bounds.getY(), 10.0f, bounds.getHeight()));
            }

            g.setColour (colour.withMultipliedAlpha (active ? 1.0f : 0.85f));
            g.fillRect (juce::Rectangle<float> (x - (active ? 1.0f : 0.75f), bounds.getY(), active ? 2.0f : 1.5f, bounds.getHeight()));

            const float half = active ? 5.0f : 4.0f, h = active ? 6.0f : 5.0f, bottom = bounds.getBottom() - 1.0f;
            const float cx = juce::jlimit (bounds.getX() + half, bounds.getRight() - half, x);
            juce::Path tri;
            tri.addTriangle (cx - half, bottom, cx + half, bottom, cx, bottom - h);
            g.fillPath (tri);
        }
    }

    gallium::skin::drawDisplayBorder (g, bounds, corner);
}

float SampleWaveformDisplay::playheadValueAt (float x) const
{
    const double start = juce::jlimit (0.0, 1.0, startSlider.getValue());
    const double end = juce::jlimit (0.0, 1.0, endSlider.getValue());
    const double v = getWidth() > 0 ? (double) x / (double) getWidth() : 0.0;
    return (float) juce::jlimit (juce::jmin (start, end), juce::jmax (start, end), v);
}

// -- Dragging the markers ----------------------------------------------------

float SampleWaveformDisplay::xFor (double value) const
{
    return (float) juce::jlimit (0.0, 1.0, value) * (float) getWidth();
}

SampleWaveformDisplay::Marker SampleWaveformDisplay::markerAt (float x) const
{
    if (summary.empty())
        return Marker::none; // no markers are drawn without a sample

    constexpr float grab = 7.0f; // px either side of a marker
    const float startX = xFor (startSlider.getValue());
    const float endX = xFor (endSlider.getValue());
    const bool startOk = startSlider.canBeEdited() && std::abs (x - startX) <= grab;
    const bool endOk = endSlider.canBeEdited() && std::abs (x - endX) <= grab;

    // A playhead wins over a marker when it's the nearer of the two.
    const float toPlayhead = distanceToPlayhead (x);
    if (toPlayhead <= grab
        && (! startOk || toPlayhead < std::abs (x - startX))
        && (! endOk || toPlayhead < std::abs (x - endX)))
        return Marker::playhead;

    // While it plays, anywhere else on the waveform grabs the playhead too
    // (a moving line is hard to catch), jumping it to where you pressed.
    if (! startOk && ! endOk && ! playheads.empty())
        return Marker::playhead;

    if (startOk && endOk)
        return std::abs (startX - endX) < 2.0f ? Marker::both
                                               : (std::abs (x - startX) <= std::abs (x - endX) ? Marker::start : Marker::end);
    return startOk ? Marker::start : (endOk ? Marker::end : Marker::none);
}

float SampleWaveformDisplay::distanceToPlayhead (float x) const
{
    float nearest = 1.0e9f;
    for (const float v : playheads)
        nearest = juce::jmin (nearest, std::abs (x - xFor (v)));
    return nearest;
}

bool SampleWaveformDisplay::hitTest (int x, int)
{
    // Away from the markers, clicks fall through to the node (to drag it).
    return dragging != Marker::none || markerAt ((float) x) != Marker::none;
}

void SampleWaveformDisplay::mouseMove (const juce::MouseEvent& e)
{
    auto m = markerAt (e.position.x);
    if (m == Marker::playhead && distanceToPlayhead (e.position.x) > 7.0f)
        m = Marker::none; // can still be pressed to jump there, but only a playhead you're on lights up
    if (m != hovered)
    {
        hovered = m;
        repaint();
    }
    setMouseCursor (m != Marker::none ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void SampleWaveformDisplay::mouseExit (const juce::MouseEvent&)
{
    if (hovered != Marker::none)
    {
        hovered = Marker::none;
        repaint();
    }
}

void SampleWaveformDisplay::mouseDown (const juce::MouseEvent& e)
{
    dragging = markerAt (e.position.x);
    dragStarted = false;
    dragDownX = e.position.x;

    if (dragging == Marker::playhead)
    {
        // Hold the sound and move it to where you pressed; it plays on from wherever it's let go.
        sampler.holdPlayheads (true);
        heldPlayheadValue = playheadValueAt (e.position.x);
        sampler.seekPlayheads (heldPlayheadValue);
        repaint();
    }
}

void SampleWaveformDisplay::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == Marker::none)
        return;

    if (dragging == Marker::playhead)
    {
        heldPlayheadValue = playheadValueAt (e.position.x);
        sampler.seekPlayheads (heldPlayheadValue);
        repaint();
        return;
    }

    if (! dragStarted)
    {
        if (std::abs (e.position.x - dragDownX) < 3.0f)
            return; // a click, not a drag (yet)

        // Markers on top of each other: dragging left moves Start, right moves End.
        if (dragging == Marker::both)
            dragging = e.position.x < dragDownX ? Marker::start : Marker::end;

        dragStarted = true;
        sliderFor (dragging).beginExternalDrag();
    }

    const double value = getWidth() > 0 ? (double) e.position.x / (double) getWidth() : 0.0;
    sliderFor (dragging).externalDragTo (value);
    repaint();
}

void SampleWaveformDisplay::mouseUp (const juce::MouseEvent& e)
{
    if (dragging == Marker::playhead)
        sampler.holdPlayheads (false);

    dragging = Marker::none;
    dragStarted = false;
    hovered = markerAt (e.position.x);
    repaint();
}

} // namespace gallium::editor
