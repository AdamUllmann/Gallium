#include "RangeNodeComponent.h"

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

RangeNodeComponent::RangeNodeComponent (gallium::RangeNode& rangeNode, MacroLinkController& linkController)
    : NodeComponent (rangeNode), range (rangeNode),
      minSlider (range.minInput, linkController),
      maxSlider (range.maxInput, linkController),
      midSlider (range.midInput, linkController)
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

    setUpValueSlider (minSlider, range.minInput, [this] { range.minInput.constantValue = (float) minSlider.getValue(); });
    setSliderCaption (minSlider, "Min");
    addAndMakeVisible (minSlider);

    setUpValueSlider (maxSlider, range.maxInput, [this] { range.maxInput.constantValue = (float) maxSlider.getValue(); });
    setSliderCaption (maxSlider, "Max");
    addAndMakeVisible (maxSlider);

    setUpValueSlider (midSlider, range.midInput, [this] { range.midInput.constantValue = (float) midSlider.getValue(); });
    setSliderCaption (midSlider, "Mid");
    addChildComponent (midSlider); // hidden until Log is checked -- see layoutExtraContent()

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

    logToggle.setBounds (area.removeFromTop (20));
    area.removeFromTop (6);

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
