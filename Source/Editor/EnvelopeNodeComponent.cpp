#include "EnvelopeNodeComponent.h"

#include "GalliumLookAndFeel.h"
#include "Skin.h"

namespace gallium::editor
{

// -- EnvelopeDisplay -------------------------------------------------------------------

EnvelopeDisplay::EnvelopeDisplay (gallium::EnvelopeNode& node, juce::Slider& attack, juce::Slider& decay,
                                  juce::Slider& sustain, juce::Slider& release)
    : envelope (node), attackSlider (attack), decaySlider (decay), sustainSlider (sustain), releaseSlider (release)
{
    setInterceptsMouseClicks (false, false); // dragging it moves the node, like any other part of it
    startTimerHz (30);
}

EnvelopeDisplay::~EnvelopeDisplay()
{
    stopTimer();
}

std::array<juce::Point<float>, 5> EnvelopeDisplay::cornerPoints (juce::Rectangle<float> area) const
{
    // Each timed stage gets width by the square root of its time (with a
    // small minimum so an instant one is still a visible corner), the
    // sustain a fixed share.
    const auto widthFor = [] (double ms) { return (float) std::sqrt (juce::jmax (0.0, ms)) + 3.0f; };
    const float a = widthFor (attackSlider.getValue());
    const float d = widthFor (decaySlider.getValue());
    const float r = widthFor (releaseSlider.getValue());
    const float hold = (a + d + r) * 0.35f;
    const float scale = area.getWidth() / (a + d + hold + r);

    const float sustain = (float) juce::jlimit (0.0, 1.0, sustainSlider.getValue());
    const auto yFor = [&area] (float level) { return area.getBottom() - level * area.getHeight(); };

    const float x0 = area.getX();
    const float x1 = x0 + a * scale;
    const float x2 = x1 + d * scale;
    const float x3 = x2 + hold * scale;
    const float x4 = area.getRight();

    return { juce::Point<float> { x0, yFor (0.0f) }, { x1, yFor (1.0f) }, { x2, yFor (sustain) },
             { x3, yFor (sustain) }, { x4, yFor (0.0f) } };
}

void EnvelopeDisplay::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto& skin = gallium::skin::get();
    const float corner = juce::jmin (skin.shape.fieldCorner, 6.0f);
    gallium::skin::drawDisplayBackground (g, bounds, corner);

    const auto area = bounds.reduced (6.0f, 6.0f);
    const auto p = cornerPoints (area);

    // Decay and release are drawn on the same easing curve the node uses:
    // quick at first, then settling (reaching 99% of the way at the end).
    const auto easeOut = [] (float t) { return (1.0f - std::pow (0.01f, t)) / 0.99f; };

    juce::Path curve;
    curve.startNewSubPath (p[0]);
    curve.lineTo (p[1]);
    for (int i = 1; i <= 16; ++i)
    {
        const float t = (float) i / 16.0f;
        curve.lineTo (p[1].x + (p[2].x - p[1].x) * t, p[1].y + (p[2].y - p[1].y) * easeOut (t));
    }
    curve.lineTo (p[3]);
    for (int i = 1; i <= 16; ++i)
    {
        const float t = (float) i / 16.0f;
        curve.lineTo (p[3].x + (p[4].x - p[3].x) * t, p[3].y + (p[4].y - p[3].y) * easeOut (t));
    }

    // A faint fill under the curve, then the line.
    juce::Path fill (curve);
    fill.lineTo (p[4].x, area.getBottom());
    fill.lineTo (p[0].x, area.getBottom());
    fill.closeSubPath();
    g.setColour (skin.colours.trace.withMultipliedAlpha (0.15f));
    g.fillPath (fill);
    g.setColour (skin.colours.trace);
    g.strokePath (curve, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Where it is now: a dot on the stage it's in.
    const auto stage = (gallium::EnvelopeNode::Stage) envelope.displayStage.load();
    if (stage != gallium::EnvelopeNode::Stage::idle)
    {
        const float level = juce::jlimit (0.0f, 1.0f, envelope.displayLevel.load());
        const float progress = envelope.displayProgress.load();
        float x = p[0].x;
        switch (stage)
        {
            case gallium::EnvelopeNode::Stage::attack:  x = p[0].x + (p[1].x - p[0].x) * progress; break;
            case gallium::EnvelopeNode::Stage::decay:   x = p[1].x + (p[2].x - p[1].x) * progress; break;
            case gallium::EnvelopeNode::Stage::sustain: x = (p[2].x + p[3].x) * 0.5f; break;
            case gallium::EnvelopeNode::Stage::release: x = p[3].x + (p[4].x - p[3].x) * progress; break;
            case gallium::EnvelopeNode::Stage::idle:
            default: break;
        }
        const auto dot = juce::Point<float> (x, area.getBottom() - level * area.getHeight());
        g.setColour (skin.colours.playhead.withMultipliedAlpha (0.25f));
        g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre (dot));
        g.setColour (skin.colours.playhead);
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (dot));
    }

    gallium::skin::drawDisplayBorder (g, bounds, corner);
}

void EnvelopeDisplay::timerCallback()
{
    const std::array<double, 4> settings { attackSlider.getValue(), decaySlider.getValue(),
                                           sustainSlider.getValue(), releaseSlider.getValue() };
    const int stage = envelope.displayStage.load();
    const float level = envelope.displayLevel.load();
    const float progress = envelope.displayProgress.load();

    if (settings != drawnSettings || stage != drawnStage
        || std::abs (level - drawnLevel) > 0.002f || std::abs (progress - drawnProgress) > 0.002f)
    {
        drawnSettings = settings;
        drawnStage = stage;
        drawnLevel = level;
        drawnProgress = progress;
        repaint();
    }
}

// -- EnvelopeNodeComponent --------------------------------------------------------------

EnvelopeNodeComponent::EnvelopeNodeComponent (gallium::EnvelopeNode& envelopeNode, MacroLinkController& linkController)
    : NodeComponent (envelopeNode), envelope (envelopeNode),
      attackSlider (envelope.attackInput, linkController),
      decaySlider (envelope.decayInput, linkController),
      sustainSlider (envelope.sustainInput, linkController),
      releaseSlider (envelope.releaseInput, linkController),
      display (envelopeNode, attackSlider, decaySlider, sustainSlider, releaseSlider)
{
    nodeWidth = 210;

    addAndMakeVisible (display);

    midiToggle.setToggleState (envelope.followMidi.load(), juce::dontSendNotification);
    midiToggle.setTooltip ("Start when a MIDI note is played, and release when it's let go. "
                           "Connect Gate to trigger it from a signal instead (or as well)");
    midiToggle.onClick = [this] { envelope.followMidi = midiToggle.getToggleState(); };
    addAndMakeVisible (midiToggle);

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

    updateSize();
}

void EnvelopeNodeComponent::setUpTimeSlider (MacroLinkableSlider& slider, gallium::InputPort& port, const juce::String& caption)
{
    slider.setSliderStyle (juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 62, 20);
    setSliderCaption (slider, caption);
    slider.setRange (0.0, (double) gallium::EnvelopeNode::maxTimeMs, 0.1);
    slider.setSkewFactorFromMidPoint (500.0);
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
    return 6 + 56 + 6       // curve display
         + 20 + 6           // Follow MIDI
         + 4 * (sliderRowHeight + 6);
}

void EnvelopeNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);

    display.setBounds (area.removeFromTop (56));
    area.removeFromTop (6);

    midiToggle.setBounds (area.removeFromTop (20));
    area.removeFromTop (6);

    for (auto* slider : { &attackSlider, &decaySlider, &sustainSlider, &releaseSlider })
    {
        slider->setBounds (area.removeFromTop (sliderRowHeight));
        area.removeFromTop (6);
    }
}

} // namespace gallium::editor
