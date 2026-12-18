#include "OutputMeter.h"
#include "Skin.h"

namespace gallium::editor
{

namespace
{
    constexpr float floorDb = -60.0f;
    constexpr int timerHz = 30;
    constexpr float fallPerTick = 24.0f / (float) timerHz / -floorDb; // 24 dB a second
    constexpr int holdTicksMax = timerHz;                              // a second
}

OutputMeter::OutputMeter()
{
    setTooltip ("Output level, left above right. The light turns red if the output clips (goes over full scale); click it to clear. "
                "CPU is how much of each audio block's time Gallium uses");
    setRepaintsOnMouseActivity (false);
    startTimerHz (timerHz);
}

float OutputMeter::toProportion (float linear) noexcept
{
    if (linear <= 0.0f)
        return 0.0f;
    return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (linear, floorDb) - floorDb) / -floorDb);
}

void OutputMeter::timerCallback()
{
    const auto reading = source ? source() : Reading {};
    const float peaks[2] { reading.peakLeft, reading.peakRight };

    bool changed = false;
    for (int ch = 0; ch < 2; ++ch)
    {
        if (peaks[ch] >= 1.0f && ! clipped)
            clipped = changed = true;

        const float level = toProportion (peaks[ch]);
        const float next = juce::jmax (level, shown[ch] - fallPerTick);
        if (! juce::approximatelyEqual (next, shown[ch]))
            changed = true;
        shown[ch] = juce::jmax (0.0f, next);

        if (level >= held[ch])
        {
            held[ch] = level;
            holdTicks[ch] = holdTicksMax;
        }
        else if (--holdTicks[ch] <= 0 && held[ch] > 0.0f)
        {
            held[ch] = shown[ch];
            changed = true;
        }
    }

    // CPU smoothed, so the number is readable rather than flickering.
    const double cpu = cpuShown + (reading.cpu - cpuShown) * 0.15;
    if (juce::roundToInt (cpu * 100.0) != juce::roundToInt (cpuShown * 100.0))
        changed = true;
    cpuShown = cpu;

    if (changed)
        repaint();
}

void OutputMeter::mouseDown (const juce::MouseEvent&)
{
    if (clipped)
    {
        clipped = false;
        repaint();
    }
}

void OutputMeter::paint (juce::Graphics& g)
{
    const auto& s = gallium::skin::get();
    auto area = getLocalBounds().toFloat().reduced (0.0f, 4.0f);

    // CPU on the right.
    auto cpuArea = area.removeFromRight (50.0f);
    const int cpuPercent = juce::roundToInt (cpuShown * 100.0);
    g.setColour (cpuPercent >= 80 ? juce::Colour (0xffe0604a) : s.colours.textDim);
    g.setFont (juce::Font (juce::FontOptions (11.5f)));
    g.drawText ("CPU " + juce::String (cpuPercent) + "%", cpuArea, juce::Justification::centredRight, false);

    // The clip light, left of the bars.
    auto light = area.removeFromLeft (8.0f).withSizeKeepingCentre (7.0f, 7.0f);
    g.setColour (clipped ? juce::Colour (0xffe8463c) : s.colours.textDim.withMultipliedAlpha (0.35f));
    g.fillEllipse (light);
    area.removeFromLeft (6.0f);

    // Two bars, left above right.
    const float barHeight = 5.0f, gap = 3.0f;
    auto bars = area.withSizeKeepingCentre (area.getWidth(), barHeight * 2.0f + gap);
    const float zeroDb = bars.getWidth();
    const float minus6 = bars.getWidth() * toProportion (0.5f);

    for (int ch = 0; ch < 2; ++ch)
    {
        auto bar = bars.removeFromTop (barHeight);
        bars.removeFromTop (gap);

        g.setColour (s.colours.textDim.withMultipliedAlpha (0.18f));
        g.fillRoundedRectangle (bar, 1.5f);

        // Green, then amber over -6 dB, red at the very top.
        const float w = bar.getWidth() * shown[ch];
        if (w > 0.0f)
        {
            juce::ColourGradient grad (juce::Colour (0xff4fc07a), bar.getX(), 0.0f, juce::Colour (0xffe8463c), bar.getX() + zeroDb, 0.0f, false);
            grad.addColour ((double) (minus6 / zeroDb), juce::Colour (0xffe0c040));
            g.setGradientFill (grad);
            g.fillRoundedRectangle (bar.withWidth (w), 1.5f);
        }

        if (held[ch] > 0.01f)
        {
            g.setColour (s.colours.textSecondary);
            g.fillRect (bar.getX() + bar.getWidth() * held[ch] - 1.0f, bar.getY(), 1.5f, bar.getHeight());
        }
    }
}

} // namespace gallium::editor
