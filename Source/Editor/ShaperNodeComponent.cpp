#include "ShaperNodeComponent.h"
#include "Skin.h"

#include <cmath>

namespace gallium::editor
{

namespace
{
    constexpr int displayHeight = 76;
}

// -- The curve -----------------------------------------------------------------------

ShaperDisplay::ShaperDisplay (gallium::ShaperNode& node) : shaper (node)
{
    setInterceptsMouseClicks (false, false);
    startTimerHz (30);
}

ShaperDisplay::~ShaperDisplay() { stopTimer(); }

ShaperDisplay::State ShaperDisplay::read() const
{
    return { shaper.getCurve(), shaper.driveInput.getShown().now, shaper.biasInput.getShown().now,
             juce::jmin (1.0f, shaper.displayPeak.load (std::memory_order_relaxed)) };
}

void ShaperDisplay::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return; // not drawn: see NodeComponent::isHiddenInOverview()

    const auto now = read();
    if (now.curve == shown.curve && std::abs (now.drive - shown.drive) < 0.05f && std::abs (now.bias - shown.bias) < 0.002f
        && std::abs (now.reach - shown.reach) < 0.004f)
        return;
    shown = now;
    repaint();
}

void ShaperDisplay::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto& skin = gallium::skin::get();
    const auto& c = skin.colours;
    const float corner = juce::jmin (skin.shape.fieldCorner, 6.0f);
    gallium::skin::drawDisplayBackground (g, bounds, corner);

    const auto plot = bounds.reduced (1.0f, 4.0f);
    g.setColour (c.displayGrid);
    g.drawVerticalLine (juce::roundToInt (plot.getCentreX()), bounds.getY() + 1.0f, bounds.getBottom() - 1.0f);
    g.drawHorizontalLine (juce::roundToInt (plot.getCentreY()), bounds.getX() + 1.0f, bounds.getRight() - 1.0f);

    // Fit whatever it reaches: past +-1 only with Bias.
    float most = 1.0f;
    for (int i = 0; i <= 20; ++i)
        most = juce::jmax (most, std::abs (gallium::ShaperNode::shape (shown.curve, (float) i * 0.1f - 1.0f, shown.drive, shown.bias)));

    juce::Path whole, used;
    for (float x = plot.getX(); x <= plot.getRight(); x += 1.0f)
    {
        const float in = (x - plot.getCentreX()) / (plot.getWidth() * 0.5f);
        const juce::Point<float> p (x, plot.getCentreY() - gallium::ShaperNode::shape (shown.curve, in, shown.drive, shown.bias) / most * plot.getHeight() * 0.5f);
        const auto add = [p] (juce::Path& path, bool starts) { if (starts) path.startNewSubPath (p); else path.lineTo (p); };
        add (whole, x <= plot.getX());
        if (std::abs (in) <= shown.reach)
            add (used, used.getCurrentPosition().isOrigin());
    }

    const juce::PathStrokeType stroke (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    const bool sounding = shown.reach > 0.004f;
    g.setColour (c.trace.withMultipliedAlpha (sounding ? 0.4f : 1.0f));
    g.strokePath (whole, stroke);
    if (sounding)
    {
        g.setColour (c.trace);
        g.strokePath (used, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    gallium::skin::drawDisplayBorder (g, bounds, corner);
}

// -- The node ------------------------------------------------------------------------

ShaperNodeComponent::ShaperNodeComponent (gallium::ShaperNode& shaperNode, MacroLinkController& linkController)
    : NodeComponent (shaperNode), shaper (shaperNode),
      driveSlider (shaper.driveInput, linkController),
      biasSlider (shaper.biasInput, linkController),
      display (shaperNode)
{
    curveToggle.setSelectedIndex ((int) shaper.getCurve());
    curveToggle.onChange = [this] (int newIndex) { shaper.setCurve ((gallium::ShaperNode::Curve) newIndex); };
    addAndMakeVisible (curveToggle);

    const auto setUp = [this] (MacroLinkableSlider& slider, gallium::InputPort& port, const char* caption, double low, double high, double step)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
        setSliderCaption (slider, caption);
        slider.setRange (low, high, step);
        slider.setValue (port.constantValue.load(), juce::dontSendNotification);
        slider.onValueChange = [&slider, &port] { port.constantValue = (float) slider.getValue(); };
        addAndMakeVisible (slider);
    };
    setUp (driveSlider, shaper.driveInput, "Drive", gallium::ShaperNode::minDriveDb, gallium::ShaperNode::maxDriveDb, 0.1);
    driveSlider.setTextValueSuffix (" dB");
    setUp (biasSlider, shaper.biasInput, "Bias", -1.0, 1.0, 0.01);
    addAndMakeVisible (display);

    updateSize();
}

int ShaperNodeComponent::getExtraContentHeight() const
{
    return 8 + 22 + 6 + 2 * (sliderRowHeight + 6) + displayHeight;
}

void ShaperNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);
    curveToggle.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);
    driveSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);
    biasSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);
    display.setBounds (area.removeFromTop (displayHeight));
}

} // namespace gallium::editor
