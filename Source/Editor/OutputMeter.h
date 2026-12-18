#pragma once

#include <JuceHeader.h>
#include <functional>

namespace gallium::editor
{

/**
    The toolbar's output meter: how loud Gallium's output is (left over
    right, -60 to 0 dB), a clip light, and how much of each audio block's
    time Gallium is using.

    It asks `source` for the loudest sample since it last asked, about 30
    times a second, so it never touches the audio thread itself; with no
    source (or nothing playing) it sits at silence. The bars fall at a
    steady rate rather than jumping, and the clip light, once lit by a
    sample at or above full scale, stays lit until clicked, so a clip in a
    loud passage isn't missed.
*/
class OutputMeter : public juce::Component,
                    public juce::SettableTooltipClient,
                    private juce::Timer
{
public:
    struct Reading
    {
        float peakLeft = 0.0f, peakRight = 0.0f; // linear, since the last reading
        double cpu = 0.0;                        // 0..1 of each block's time
    };

    OutputMeter();

    /** Where readings come from (the processor, through the editor). */
    std::function<Reading()> source;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

    static constexpr int preferredWidth = 128;

private:
    void timerCallback() override;
    static float toProportion (float linear) noexcept;

    float shown[2] {};   // displayed level, as 0..1 of the bar
    float held[2] {};    // peak hold, same units
    int holdTicks[2] {};
    bool clipped = false;
    double cpuShown = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OutputMeter)
};

} // namespace gallium::editor
