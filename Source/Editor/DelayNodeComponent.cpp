#include "DelayNodeComponent.h"

namespace gallium::editor
{

DelayNodeComponent::DelayNodeComponent (gallium::DelayNode& delayNode, MacroLinkController& linkController)
    : NodeComponent (delayNode), delay (delayNode),
      timeSlider (delay.timeInput, linkController)
{
    timeModeToggle.setSelectedIndex ((int) delay.getTimeMode());
    timeModeToggle.onChange = [this] (int newIndex)
    {
        // A genuine user action, unlike applyTimeModeToSlider() being
        // called from this component's own constructor below -- see this
        // class's own comment for why forceDetach() belongs specifically
        // here and not inside applyTimeModeToSlider() itself (the same
        // reasoning OscillatorNodeComponent's own freqModeToggle follows).
        timeSlider.forceDetach();
        delay.setTimeMode (static_cast<gallium::DelayNode::TimeMode> (newIndex));
        applyTimeModeToSlider();
        if (delay.getTimeMode() == gallium::DelayNode::TimeMode::bpm)
            delay.chooseNoteLength (delay.getAnchoredLength()); // the user's choice from here on, so it's saved
        updateSize();
    };
    addAndMakeVisible (timeModeToggle);

    timeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    timeSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    setSliderCaption (timeSlider, "Time");
    timeSlider.onValueChange = [this] { applySliderValueToNode(); };
    addAndMakeVisible (timeSlider);

    followLiveTempoToggle.setButtonText ("Live tempo");
    followLiveTempoToggle.setToggleState (delay.getFollowLiveTempo(), juce::dontSendNotification);
    followLiveTempoToggle.onClick = [this]
    {
        delay.setFollowLiveTempo (followLiveTempoToggle.getToggleState());
    };
    addChildComponent (followLiveTempoToggle); // hidden until BPM mode is selected -- see layoutExtraContent()

    syncStraightButton.setClickingTogglesState (true);
    syncStraightButton.setToggleState (delay.getSyncStraight(), juce::dontSendNotification);
    syncStraightButton.onClick = [this]
    {
        // Never allow every family to be off at once -- the step list
        // would be empty and the slider would have nothing to show. If
        // this click would do that, revert it rather than silently
        // falling back to some other family lighting up instead.
        if (! syncStraightButton.getToggleState() && ! syncTripletButton.getToggleState() && ! syncDottedButton.getToggleState())
            syncStraightButton.setToggleState (true, juce::dontSendNotification);

        delay.setSyncStraight (syncStraightButton.getToggleState());
        if (delay.getTimeMode() == gallium::DelayNode::TimeMode::bpm)
            rebuildSteps (false);
    };
    addChildComponent (syncStraightButton); // hidden until BPM mode is selected -- see layoutExtraContent()

    syncTripletButton.setClickingTogglesState (true);
    syncTripletButton.setToggleState (delay.getSyncTriplet(), juce::dontSendNotification);
    syncTripletButton.onClick = [this]
    {
        if (! syncStraightButton.getToggleState() && ! syncTripletButton.getToggleState() && ! syncDottedButton.getToggleState())
            syncTripletButton.setToggleState (true, juce::dontSendNotification);

        delay.setSyncTriplet (syncTripletButton.getToggleState());
        if (delay.getTimeMode() == gallium::DelayNode::TimeMode::bpm)
            rebuildSteps (false);
    };
    addChildComponent (syncTripletButton);

    syncDottedButton.setClickingTogglesState (true);
    syncDottedButton.setToggleState (delay.getSyncDotted(), juce::dontSendNotification);
    syncDottedButton.onClick = [this]
    {
        if (! syncStraightButton.getToggleState() && ! syncTripletButton.getToggleState() && ! syncDottedButton.getToggleState())
            syncDottedButton.setToggleState (true, juce::dontSendNotification);

        delay.setSyncDotted (syncDottedButton.getToggleState());
        if (delay.getTimeMode() == gallium::DelayNode::TimeMode::bpm)
            rebuildSteps (false);
    };
    addChildComponent (syncDottedButton);

    applyTimeModeToSlider(); // sets up timeSlider correctly for the starting mode

    updateSize();
}

DelayNodeComponent::~DelayNodeComponent()
{
    stopTimer();
}

void DelayNodeComponent::timerCallback()
{
    if (delay.getTimeMode() != gallium::DelayNode::TimeMode::bpm)
    {
        stopTimer();
        return;
    }

    if (timeSlider.isMouseButtonDown())
        return; // don't fight an active drag gesture

    // Its own length: that's what the slider already shows.
    if (delay.timeInput.mode.load (std::memory_order_relaxed) == gallium::InputSourceMode::constant && ! delay.getFollowLiveTempo())
        return;

    const double targetLength = gallium::TempoSync::lengthInQuarterNotesFromDurationSeconds (
        delay.getLastKnownBpm(), (double) delay.getLastEffectiveDelayMs() * 0.001);
    const int nearest = gallium::TempoSync::findNearestStepIndex (currentSteps, targetLength);

    if (nearest >= 0)
        timeSlider.setValue ((double) nearest, juce::dontSendNotification);
}

void DelayNodeComponent::rebuildSteps (bool deriveAnchorFromConstantValue)
{
    currentSteps = gallium::TempoSync::collectLabeledSteps (
        delay.getSyncStraight(), delay.getSyncTriplet(), delay.getSyncDotted());

    const int numSteps = (int) currentSteps.size();
    if (numSteps <= 0)
        return; // shouldn't normally happen -- the sync buttons refuse to leave all three off -- but a text-mode edit could still produce this; leave the slider as it was rather than set an invalid range.

    timeSlider.setRange (0.0, (double) (numSteps - 1), 1.0);

    // Reposition on whichever step is nearest the relevant target -- the
    // node's *current constant ms value* when freshly entering BPM mode
    // (deriveAnchorFromConstantValue), or its *existing anchor* when just
    // reacting to a sync family toggle change (the anchor is what's
    // actually driving the sound by then; the constant ms value isn't
    // kept in sync with it -- see DelayNode.h) -- not a raw index clamp,
    // so the display and the DSP's own anchor always agree.
    const double targetLength = deriveAnchorFromConstantValue && ! delay.isNoteLengthChosen()
        ? gallium::TempoSync::lengthInQuarterNotesFromDurationSeconds (
              delay.getLastKnownBpm(), (double) delay.timeInput.constantValue.load() * 0.001)
        : delay.getAnchoredLength();

    const int nearest = gallium::TempoSync::findNearestStepIndex (currentSteps, targetLength);
    const int chosen = nearest >= 0 ? nearest : 0;

    timeSlider.setValue ((double) chosen, juce::dontSendNotification);
    if (! (delay.isNoteLengthChosen() && gallium::TempoSync::isOwnLength (targetLength))) // a length of its own stays as it is
        delay.setAnchoredLength (currentSteps[(size_t) chosen].lengthInQuarterNotes);
    timeSlider.updateText();
}

void DelayNodeComponent::applyTimeModeToSlider()
{
    const auto mode = delay.getTimeMode();

    // Safe to call unconditionally here, unlike forceDetach() (see this
    // class's own comment) -- this only gates whether a *new* macro
    // attachment can start, never touches an existing one, so running it
    // again during this component's own construction (via the call at the
    // bottom of the constructor) can't destroy anything.
    timeSlider.setMacroLinkingAllowed (mode != gallium::DelayNode::TimeMode::bpm);

    timeSlider.setTooltip (mode == gallium::DelayNode::TimeMode::bpm ? "How long the delay is. You can also type any length into the box, like 5/16 or 7/8."
                                                                     : juce::String());
    if (mode != gallium::DelayNode::TimeMode::bpm)
        stopTimer();

    if (mode == gallium::DelayNode::TimeMode::milliseconds)
    {
        timeSlider.textFromValueFunction = nullptr;
        timeSlider.valueFromTextFunction = nullptr;
        timeSlider.setRange (0.0, (double) gallium::DelayNode::maxDelayMs, 0.1);
        timeSlider.setSkewFactorFromMidPoint (300.0);
        timeSlider.setTextValueSuffix (" ms");
        timeSlider.setValue (delay.timeInput.constantValue.load(), juce::dontSendNotification);
        return;
    }

    if (mode == gallium::DelayNode::TimeMode::samples)
    {
        // The ring buffer's real capacity depends on the live sample rate,
        // which this UI component has no access to -- this is a
        // reasonable, generous fixed range (2 seconds at 48kHz); the
        // DSP's own clamp against the real ring buffer size is what
        // actually keeps this safe regardless of what the slider shows or
        // what the live sample rate turns out to be.
        timeSlider.textFromValueFunction = nullptr;
        timeSlider.valueFromTextFunction = nullptr;
        timeSlider.setRange (0.0, 96000.0, 1.0);
        timeSlider.setSkewFactorFromMidPoint (4000.0);
        timeSlider.setTextValueSuffix (" smp");
        timeSlider.setValue (delay.timeInput.constantValue.load(), juce::dontSendNotification);
        return;
    }

    // BPM mode: the slider becomes a discrete index into currentSteps
    // rather than a continuous ms control. Its text box shows the step's
    // label (e.g. "1/4 t") instead of a raw number.
    timeSlider.setTextValueSuffix ({});
    timeSlider.textFromValueFunction = [this] (double v) -> juce::String
    {
        const int idx = (int) v;
        if (const double own = delay.getAnchoredLength(); gallium::TempoSync::isOwnLength (own)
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
            delay.chooseNoteLength (typed);
        }
        return (double) juce::jmax (0, gallium::TempoSync::findNearestStepIndex (currentSteps, typed));
    };

    rebuildSteps (true); // fresh anchor derived from whatever ms value is currently in the input
    timeSlider.setSkewFactor (1.0); // linear -- this is now an integer step index, not a skewed ms range
    startTimerHz (20);
}

void DelayNodeComponent::applySliderValueToNode()
{
    const auto mode = delay.getTimeMode();

    if (mode != gallium::DelayNode::TimeMode::bpm)
    {
        delay.timeInput.constantValue = (float) timeSlider.getValue();
        return;
    }

    const int idx = (int) timeSlider.getValue();
    if (idx < 0 || idx >= (int) currentSteps.size())
        return;

    // The step the slider is on -- unless that's only where a length just typed in put it.
    const bool justTyped = typedLength > 0.0 && idx == gallium::TempoSync::findNearestStepIndex (currentSteps, typedLength);
    const double length = justTyped ? typedLength : currentSteps[(size_t) idx].lengthInQuarterNotes;
    typedLength = 0.0;
    delay.chooseNoteLength (length); // the authoritative state driving BPM mode's direct (Live tempo off) computation

    // Also keep the plain constant ms value in a sensible state -- used
    // as a starting point if the user switches to ms/Samples mode, and as
    // the raw target the search-based path snaps against when "Live
    // tempo" is on.
    const double durationSeconds = gallium::TempoSync::durationSecondsFromLengthInQuarterNotes (delay.getLastKnownBpm(), length);
    if (durationSeconds > 0.0)
        delay.timeInput.constantValue = (float) (durationSeconds * 1000.0);
}

int DelayNodeComponent::getExtraContentHeight() const
{
    int height = 8 + 22 + 6   // time mode toggle
                + sliderRowHeight + 6; // time slider

    if (delay.getTimeMode() == gallium::DelayNode::TimeMode::bpm)
        height += 20 + 6      // "Live tempo" checkbox
                + 22 + 6;     // sync family toggle row

    return height;
}

void DelayNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);

    timeModeToggle.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);

    timeSlider.setBounds (area.removeFromTop (sliderRowHeight));

    const bool bpmMode = delay.getTimeMode() == gallium::DelayNode::TimeMode::bpm;
    followLiveTempoToggle.setVisible (bpmMode);
    syncStraightButton.setVisible (bpmMode);
    syncTripletButton.setVisible (bpmMode);
    syncDottedButton.setVisible (bpmMode);

    if (bpmMode)
    {
        area.removeFromTop (6);
        followLiveTempoToggle.setBounds (area.removeFromTop (20));

        area.removeFromTop (6);
        auto row = area.removeFromTop (22);
        const int buttonWidth = row.getWidth() / 3;
        syncStraightButton.setBounds (row.removeFromLeft (buttonWidth).reduced (2, 0));
        syncTripletButton.setBounds (row.removeFromLeft (buttonWidth).reduced (2, 0));
        syncDottedButton.setBounds (row.reduced (2, 0));
    }
}

} // namespace gallium::editor
