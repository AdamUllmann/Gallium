#include "RandomNodeComponent.h"

#include "Skin.h"

#include <array>
#include <cmath>

namespace gallium::editor
{

using gallium::RandomNode;

// -- Preview --------------------------------------------------------------------------

namespace
{
    // A fixed run of "random" values, so the preview only changes when a
    // setting does: the first seven hand-picked, the rest from a fixed seed.
    constexpr int numPreviewValues = 40;
    const std::array<float, numPreviewValues> previewValues = []
    {
        std::array<float, numPreviewValues> v {};
        const float first[] = { 0.15f, 0.8f, -0.45f, 0.3f, -0.85f, 0.55f, -0.1f };
        juce::Random r (20261202);
        for (int i = 0; i < numPreviewValues; ++i)
            v[(size_t) i] = i < 7 ? first[i] : r.nextFloat() * 1.8f - 0.9f;
        return v;
    }();

    constexpr float fewestSteps = 2.0f, mostSteps = 24.0f;
    constexpr double slowestHz = 0.1, fastestHz = 20000.0;
}

float RandomPreview::stepsAcross (double ms) noexcept
{
    const double hz = 1000.0 / juce::jmax (1.0e-6, ms);
    const double u = juce::jlimit (0.0, 1.0, std::log (hz / slowestHz) / std::log (fastestHz / slowestHz));
    return fewestSteps * std::pow (mostSteps / fewestSteps, (float) u);
}

RandomPreview::RandomPreview (RandomNode& node, std::function<double()> stepMsFn)
    : random (node), stepMs (std::move (stepMsFn))
{
    setInterceptsMouseClicks (false, false);
    startTimerHz (15);
}

RandomPreview::~RandomPreview() { stopTimer(); }

float RandomPreview::smoothShown() const
{
    // A connected Smooth shows the value it last had.
    if (random.smoothInput.mode.load (std::memory_order_relaxed) == gallium::InputSourceMode::constant)
        return juce::jlimit (0.0f, 1.0f, random.smoothInput.constantValue.load (std::memory_order_relaxed));
    return random.getLastSmooth();
}

void RandomPreview::timerCallback()
{
    const float smooth = smoothShown();
    const int shape = (int) random.getGlideShape();
    const float steps = stepMs != nullptr ? stepsAcross (stepMs()) : 6.0f;
    if (std::abs (smooth - shownSmooth) > 1.0e-4f || shape != shownShape || std::abs (steps - shownSteps) > 1.0e-3f)
    {
        shownSmooth = smooth;
        shownShape = shape;
        shownSteps = steps;
        repaint();
    }
}

void RandomPreview::paint (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    const auto bounds = getLocalBounds().toFloat();
    const float corner = juce::jmin (skin.shape.fieldCorner, 5.0f);
    gallium::skin::drawDisplayBackground (g, bounds, corner);

    const auto area = bounds.reduced (5.0f, 6.0f);
    g.setColour (skin.colours.textDim.withAlpha (0.25f));
    g.drawHorizontalLine (juce::roundToInt (area.getCentreY()), area.getX(), area.getRight());

    // Step 0 is the value already held when the preview starts; each
    // later step picks a new one and glides there. A fractional count
    // just runs off the right edge, so the spacing changes smoothly as
    // Time is dragged.
    const float stepsShown = shownSteps > 0.0f ? shownSteps : 6.0f;
    const int steps = juce::jmin (numPreviewValues - 1, (int) std::ceil (stepsShown));
    const float stepWidth = area.getWidth() / stepsShown;
    const float smooth = smoothShown();
    const auto shape = random.getGlideShape();
    const auto yFor = [&] (float v) { return area.getCentreY() - v * area.getHeight() * 0.5f; };

    // Faint marks where each new value is picked.
    g.setColour (skin.colours.textDim.withAlpha (0.18f));
    for (int s = 1; s < steps; ++s)
        g.drawVerticalLine (juce::roundToInt (area.getX() + stepWidth * (float) s), area.getY(), area.getBottom());

    juce::Path path;
    path.startNewSubPath (area.getX(), yFor (previewValues[0]));
    const int pointsPerStep = juce::jlimit (6, 48, juce::roundToInt (stepWidth * 1.5f));
    g.saveState();
    g.reduceClipRegion (area.toNearestInt());
    for (int s = 0; s < steps; ++s)
    {
        const float from = previewValues[s], to = previewValues[s + 1];
        const float x0 = area.getX() + stepWidth * (float) s;
        for (int k = 0; k <= pointsPerStep; ++k)
        {
            const float t = (float) k / (float) pointsPerStep; // through the step
            const float v = smooth <= 0.0f ? to
                                           : from + (to - from) * RandomNode::shapeGlide (shape, t / smooth);
            if (k == 0 && smooth <= 0.0f)
                path.lineTo (x0, yFor (to)); // the instant jump
            path.lineTo (x0 + stepWidth * t, yFor (v));
        }
    }

    g.setColour (skin.colours.trace);
    g.strokePath (path, juce::PathStrokeType (1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    g.restoreState();
    gallium::skin::drawDisplayBorder (g, bounds, corner);
}

// -- Node component ----------------------------------------------------------------

RandomNodeComponent::RandomNodeComponent (RandomNode& randomNode, MacroLinkController& linkController)
    : NodeComponent (randomNode), random (randomNode),
      timeSlider (random.timeInput, linkController),
      smoothSlider (random.smoothInput, linkController),
      preview (randomNode, [this] { return currentStepMs(); })
{
    timeModeToggle.setSelectedIndex ((int) random.getTimeMode());
    timeModeToggle.onChange = [this] (int newIndex)
    {
        // Keep the same speed in the new unit.
        const double ms = currentStepMs();
        const double sr = random.getSampleRate() > 0.0 ? random.getSampleRate() : 44100.0;

        timeSlider.forceDetach();
        const auto mode = static_cast<RandomNode::TimeMode> (newIndex);
        random.setTimeMode (mode);

        if (mode == RandomNode::TimeMode::samples)
            random.timeInput.constantValue = (float) juce::jlimit (1.0, (double) RandomNode::maxTimeSamples, std::round (ms * 0.001 * sr));
        else if (mode == RandomNode::TimeMode::hz)
            random.timeInput.constantValue = (float) juce::jlimit ((double) RandomNode::minTimeHz, (double) RandomNode::maxTimeHz,
                                                                   1000.0 / juce::jmax (1.0e-6, ms));
        else // ms, and BPM, which picks the note length nearest this many ms
            random.timeInput.constantValue = (float) juce::jlimit (0.01, (double) RandomNode::maxTimeMs, ms);

        applyTimeModeToSlider (true);
        updateSize();
    };
    addAndMakeVisible (timeModeToggle);

    timeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    timeSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    setSliderCaption (timeSlider, "Time");
    timeSlider.setTooltip ("How long each random value lasts before a new one is picked. In BPM you can also type any length into the box, like 5/16.");
    timeSlider.onValueChange = [this] { applySliderValueToNode(); };
    addAndMakeVisible (timeSlider);

    const auto setUpSyncButton = [this] (juce::TextButton& button, bool initial, std::function<void (bool)> apply)
    {
        button.setClickingTogglesState (true);
        button.setToggleState (initial, juce::dontSendNotification);
        button.onClick = [this, &button, apply]
        {
            // Never all three off: there'd be no note lengths to pick.
            if (! syncStraightButton.getToggleState() && ! syncTripletButton.getToggleState() && ! syncDottedButton.getToggleState())
                button.setToggleState (true, juce::dontSendNotification);
            apply (button.getToggleState());
            if (random.getTimeMode() == RandomNode::TimeMode::bpm)
                rebuildSteps (false);
        };
        addChildComponent (button); // shown in BPM mode only
    };
    setUpSyncButton (syncStraightButton, random.getSyncStraight(), [this] (bool on) { random.setSyncStraight (on); });
    setUpSyncButton (syncTripletButton,  random.getSyncTriplet(),  [this] (bool on) { random.setSyncTriplet (on); });
    setUpSyncButton (syncDottedButton,   random.getSyncDotted(),   [this] (bool on) { random.setSyncDotted (on); });

    smoothSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    smoothSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    setSliderCaption (smoothSlider, "Smooth");
    smoothSlider.setTooltip ("How much of each step glides to the new value instead of jumping");
    smoothSlider.setRange (0.0, 1.0, 0.001);
    smoothSlider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
    smoothSlider.valueFromTextFunction = [] (const juce::String& text)
    {
        return juce::jlimit (0.0, 1.0, text.retainCharacters ("0123456789.-").getDoubleValue() / 100.0);
    };
    smoothSlider.setValue (random.smoothInput.constantValue.load(), juce::dontSendNotification);
    smoothSlider.updateText();
    smoothSlider.onValueChange = [this] { random.smoothInput.constantValue = (float) smoothSlider.getValue(); };
    addAndMakeVisible (smoothSlider);

    // Item ids are the GlideShape values plus one.
    glideBox.addItemList ({ "Linear", "Ease in", "Ease out", "Ease in and out" }, 1);
    glideBox.setSelectedId ((int) random.getGlideShape() + 1, juce::dontSendNotification);
    glideBox.setTooltip ("Glide shape: the curve Smooth glides along");
    glideBox.getProperties().set ("fontSize", 12.5f);
    glideBox.onChange = [this]
    {
        if (const int id = glideBox.getSelectedId(); id > 0)
            random.setGlideShape (static_cast<RandomNode::GlideShape> (id - 1));
    };
    addAndMakeVisible (glideBox);

    addAndMakeVisible (preview);

    // A patch opened in BPM keeps its saved note length.
    applyTimeModeToSlider (! random.hasNoteLength());
    updateSize();
}

RandomNodeComponent::~RandomNodeComponent()
{
    stopTimer();
}

double RandomNodeComponent::currentStepMs() const
{
    if (random.timeInput.mode.load (std::memory_order_relaxed) != gallium::InputSourceMode::constant)
        return (double) random.getLastEffectiveIntervalMs();

    const double value = (double) random.timeInput.constantValue.load();
    const double sr = random.getSampleRate() > 0.0 ? random.getSampleRate() : 44100.0;

    switch (random.getTimeMode())
    {
        case RandomNode::TimeMode::samples:      return value / sr * 1000.0;
        case RandomNode::TimeMode::milliseconds: return value;
        case RandomNode::TimeMode::hz:           return 1000.0 / juce::jmax ((double) RandomNode::minTimeHz, value);
        case RandomNode::TimeMode::bpm:
        default:
            return gallium::TempoSync::durationSecondsFromLengthInQuarterNotes (random.getLastKnownBpm(), random.getAnchoredLength()) * 1000.0;
    }
}

void RandomNodeComponent::timerCallback()
{
    if (random.getTimeMode() != RandomNode::TimeMode::bpm)
    {
        stopTimer();
        return;
    }

    // A connected Time: show the note length it's currently snapped to.
    if (timeSlider.isMouseButtonDown()
        || random.timeInput.mode.load (std::memory_order_relaxed) == gallium::InputSourceMode::constant)
        return;

    const double length = gallium::TempoSync::lengthInQuarterNotesFromDurationSeconds (
        random.getLastKnownBpm(), (double) random.getLastEffectiveIntervalMs() * 0.001);
    if (const int nearest = gallium::TempoSync::findNearestStepIndex (currentSteps, length); nearest >= 0)
        timeSlider.setValue ((double) nearest, juce::dontSendNotification);
}

void RandomNodeComponent::rebuildSteps (bool deriveFromConstantValue)
{
    currentSteps = gallium::TempoSync::collectLabeledSteps (random.getSyncStraight(), random.getSyncTriplet(), random.getSyncDotted());
    const int numSteps = (int) currentSteps.size();
    if (numSteps <= 0)
        return;

    timeSlider.setRange (0.0, (double) (numSteps - 1), 1.0);

    // Entering BPM: the nearest note length to Time (in ms). A sync
    // toggle: the nearest to the length already in use.
    const double target = deriveFromConstantValue
        ? gallium::TempoSync::lengthInQuarterNotesFromDurationSeconds (
              random.getLastKnownBpm(), (double) random.timeInput.constantValue.load() * 0.001)
        : random.getAnchoredLength();

    const int nearest = gallium::TempoSync::findNearestStepIndex (currentSteps, target);
    const int chosen = nearest >= 0 ? nearest : 0;
    timeSlider.setValue ((double) chosen, juce::dontSendNotification);
    if (deriveFromConstantValue || ! gallium::TempoSync::isOwnLength (target)) // a length of its own stays as it is
        applySliderValueToNode();
    timeSlider.updateText();
}

void RandomNodeComponent::applyTimeModeToSlider (bool deriveFromTime)
{
    const auto mode = random.getTimeMode();
    timeSlider.setMacroLinkingAllowed (mode != RandomNode::TimeMode::bpm);

    if (mode != RandomNode::TimeMode::bpm)
    {
        stopTimer();
        currentSteps.clear();
        timeSlider.textFromValueFunction = nullptr;
        timeSlider.valueFromTextFunction = nullptr;

        if (mode == RandomNode::TimeMode::samples)
        {
            timeSlider.setRange (1.0, (double) RandomNode::maxTimeSamples, 1.0);
            timeSlider.setSkewFactorFromMidPoint (400.0);
            timeSlider.setTextValueSuffix (" smp");
        }
        else if (mode == RandomNode::TimeMode::hz)
        {
            timeSlider.setRange ((double) RandomNode::minTimeHz, (double) RandomNode::maxTimeHz, 0.01);
            timeSlider.setSkewFactorFromMidPoint (20.0);
            timeSlider.setTextValueSuffix ({});
            // Fewer decimals as it grows: "0.25 Hz", "12.5 Hz", "44100 Hz".
            timeSlider.textFromValueFunction = [] (double v)
            {
                const int decimals = v < 10.0 ? 2 : (v < 100.0 ? 1 : 0);
                return juce::String (v, decimals) + " Hz";
            };
            timeSlider.valueFromTextFunction = [] (const juce::String& text)
            {
                return text.retainCharacters ("0123456789.").getDoubleValue();
            };
        }
        else
        {
            timeSlider.setRange (0.01, (double) RandomNode::maxTimeMs, 0.01);
            timeSlider.setSkewFactorFromMidPoint (150.0);
            timeSlider.setTextValueSuffix (" ms");
        }

        timeSlider.setValue (random.timeInput.constantValue.load(), juce::dontSendNotification);
        timeSlider.updateText();
        return;
    }

    // BPM: the slider is an index into currentSteps, labelled "1/8 t" etc.
    timeSlider.setTextValueSuffix ({});
    timeSlider.textFromValueFunction = [this] (double v) -> juce::String
    {
        const int idx = (int) v;
        if (const double own = random.getAnchoredLength(); gallium::TempoSync::isOwnLength (own)
                                                         && idx == gallium::TempoSync::findNearestStepIndex (currentSteps, own))
            return gallium::TempoSync::lengthToText (own); // typed in: "5/16"
        return (idx >= 0 && idx < (int) currentSteps.size()) ? currentSteps[(size_t) idx].label : juce::String();
    };
    timeSlider.valueFromTextFunction = [this] (const juce::String& text) -> double
    {
        // Any length at all: one that isn't a step ("5/16") is kept as it is,
        // with the slider on the step nearest it.
        const double typed = gallium::TempoSync::lengthFromText (text);
        if (typed <= 0.0)
            return timeSlider.getValue(); // not a length: leave it unchanged
        if (gallium::TempoSync::isOwnLength (typed))
        {
            typedLength = typed;
            random.setAnchoredLength (typed);
        }
        return (double) juce::jmax (0, gallium::TempoSync::findNearestStepIndex (currentSteps, typed));
    };

    rebuildSteps (deriveFromTime);
    timeSlider.setSkewFactor (1.0);
    startTimerHz (20);
}

void RandomNodeComponent::applySliderValueToNode()
{
    if (random.getTimeMode() != RandomNode::TimeMode::bpm)
    {
        random.timeInput.constantValue = (float) timeSlider.getValue();
        return;
    }

    const int idx = (int) timeSlider.getValue();
    if (idx < 0 || idx >= (int) currentSteps.size())
        return;

    // The step the slider is on -- unless that's only where a length just typed in put it.
    const bool justTyped = typedLength > 0.0 && idx == gallium::TempoSync::findNearestStepIndex (currentSteps, typedLength);
    const double length = justTyped ? typedLength : currentSteps[(size_t) idx].lengthInQuarterNotes;
    typedLength = 0.0;
    random.setAnchoredLength (length);

    // Keep Time (ms) matching, for a later switch back to ms or Samples.
    const double seconds = gallium::TempoSync::durationSecondsFromLengthInQuarterNotes (random.getLastKnownBpm(), length);
    if (seconds > 0.0)
        random.timeInput.constantValue = (float) (seconds * 1000.0);
}

void RandomNodeComponent::paint (juce::Graphics& g)
{
    NodeComponent::paint (g);
    if (isOverview())
        return;

    // "Glide" over the drop-down, drawn the way the slider captions are.
    const auto& s = gallium::skin::get();
    const bool upper = s.style.captions == gallium::skin::CaptionStyle::upper;
    auto font = juce::Font (juce::FontOptions (s.shape.captionFontSize, upper ? juce::Font::bold : juce::Font::plain));
    if (upper)
        font = font.withExtraKerningFactor (0.06f);
    g.setFont (font);
    g.setColour (s.colours.textDim);
    g.drawText (upper ? "GLIDE" : "Glide", glideCaptionArea, juce::Justification::centredLeft, true);
}

int RandomNodeComponent::getExtraContentHeight() const
{
    int height = 8 + 22 + 6                // unit toggle
               + sliderRowHeight + 6;      // Time
    if (random.getTimeMode() == RandomNode::TimeMode::bpm)
        height += 22 + 6;                  // 4/4 Trip Dot
    height += sliderRowHeight + 6          // Smooth
            + sliderCaptionHeight + 22 + 6 // glide shape, captioned like the sliders
            + 40;                          // preview
    return height;
}

void RandomNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);

    timeModeToggle.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);
    timeSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);

    const bool bpm = random.getTimeMode() == RandomNode::TimeMode::bpm;
    syncStraightButton.setVisible (bpm);
    syncTripletButton.setVisible (bpm);
    syncDottedButton.setVisible (bpm);
    if (bpm)
    {
        auto row = area.removeFromTop (22);
        const int w = row.getWidth() / 3;
        syncStraightButton.setBounds (row.removeFromLeft (w).reduced (2, 0));
        syncTripletButton.setBounds (row.removeFromLeft (w).reduced (2, 0));
        syncDottedButton.setBounds (row.reduced (2, 0));
        area.removeFromTop (6);
    }

    smoothSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);
    glideCaptionArea = area.removeFromTop (sliderCaptionHeight).withTrimmedLeft (3);
    glideBox.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);
    preview.setBounds (area.removeFromTop (40));
}

} // namespace gallium::editor
