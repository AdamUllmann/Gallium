#include "SampleWaveformDisplay.h"
#include "Skin.h"

#include <cmath>

namespace gallium::editor
{

SampleWaveformDisplay::SampleWaveformDisplay (gallium::SamplerNode& samplerNode,
                                               juce::Slider& startSliderToRead,
                                               juce::Slider& endSliderToRead)
    : sampler (samplerNode), startSlider (startSliderToRead), endSlider (endSliderToRead)
{
    // Purely a display -- never wants mouse input itself, same as
    // FilterResponseGraph's own reasoning.
    setInterceptsMouseClicks (false, false);
    startTimerHz (20);
}

SampleWaveformDisplay::~SampleWaveformDisplay()
{
    stopTimer();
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

void SampleWaveformDisplay::timerCallback()
{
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

    // Crop markers: a line with a small tab at the top.
    g.setColour (skin.colours.traceAlt);
    for (const float x : { startX, endX })
    {
        g.drawVerticalLine ((int) x, bounds.getY(), bounds.getBottom());
        g.fillRoundedRectangle (juce::jlimit (bounds.getX(), bounds.getRight() - 6.0f, x - 3.0f), bounds.getY() + 1.0f, 6.0f, 4.0f, 1.5f);
    }

    gallium::skin::drawDisplayBorder (g, bounds, corner);
}

} // namespace gallium::editor
