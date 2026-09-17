#include "OscillatorNodeComponent.h"

namespace gallium::editor
{

OscillatorNodeComponent::OscillatorNodeComponent (gallium::OscillatorNode& oscillatorNode, MacroLinkController& linkController)
    : NodeComponent (oscillatorNode), osc (oscillatorNode),
      freqSlider (osc.frequencyInput, linkController),
      detuneSlider (osc.detuneInput, linkController),
      phaseSlider (osc.phaseInput, linkController)
{
    freqModeToggle.setSelectedIndex ((int) osc.getFrequencyMode());
    freqModeToggle.onChange = [this] (int newIndex)
    {
        // A genuine user action, unlike applyFrequencyModeToSlider() being
        // called from this component's own constructor below -- see this
        // class's own comment for why forceDetach() belongs specifically
        // here and not inside applyFrequencyModeToSlider() itself.
        freqSlider.forceDetach();
        osc.setFrequencyMode (static_cast<gallium::OscillatorNode::FrequencyMode> (newIndex));
        applyFrequencyModeToSlider();
        updateSize();
    };
    addAndMakeVisible (freqModeToggle);

    freqSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    freqSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    freqSlider.onValueChange = [this] { applySliderValueToNode(); };
    addAndMakeVisible (freqSlider);

    // Linear, not skewed -- unlike freqSlider's Hz range, this one is
    // bipolar around 0 (see OscillatorNode.h's own comment on why the
    // range is as wide as +-2400 cents), and JUCE's skew-from-midpoint
    // mechanism is built around a strictly-positive range narrowing
    // toward one end, not a symmetric zero-centred one -- fine adjustment
    // near 0 (the common case) is still available via the text box.
    detuneSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    detuneSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    detuneSlider.setRange ((double) gallium::OscillatorNode::minDetuneCents, (double) gallium::OscillatorNode::maxDetuneCents, 1.0);
    detuneSlider.setTextValueSuffix (" cents");
    detuneSlider.setValue (osc.detuneInput.constantValue.load(), juce::dontSendNotification);
    detuneSlider.onValueChange = [this] { osc.detuneInput.constantValue = (float) detuneSlider.getValue(); };
    addAndMakeVisible (detuneSlider);

    waveBox.addItem ("Sine", 1);
    waveBox.addItem ("Saw", 2);
    waveBox.addItem ("Square", 3);
    waveBox.addItem ("Triangle", 4);
    waveBox.setSelectedId ((int) osc.getWaveform() + 1, juce::dontSendNotification);
    waveBox.onChange = [this]
    {
        osc.setWaveform (static_cast<gallium::OscillatorNode::Waveform> (waveBox.getSelectedId() - 1));
    };
    addAndMakeVisible (waveBox);

    const bool startsOnMidi = osc.frequencyInput.mode.load() == gallium::InputSourceMode::midi;
    midiToggle.setButtonText ("Freq follows MIDI");
    midiToggle.setToggleState (startsOnMidi, juce::dontSendNotification);
    freqSlider.setEnabled (! startsOnMidi);
    midiToggle.onClick = [this]
    {
        if (midiToggle.getToggleState())
        {
            osc.frequencyInput.macroSource = nullptr; // clear any stale macro attachment on the way to MIDI mode
            osc.frequencyInput.midiType = gallium::MidiSourceType::noteFrequencyHz;
            osc.frequencyInput.mode = gallium::InputSourceMode::midi;
            freqSlider.setEnabled (false);
        }
        else
        {
            osc.frequencyInput.mode = gallium::InputSourceMode::constant;
            freqSlider.setEnabled (true);
        }
        updateSize(); // polyToggle's own visibility depends on this same mode -- see layoutExtraContent()
    };
    addAndMakeVisible (midiToggle);

    polyToggle.setButtonText ("Poly");
    polyToggle.setTooltip ("Hold more than one MIDI note at once and hear all of them -- see OscillatorNode.h for exactly what this does.");
    polyToggle.setToggleState (osc.getPolyMode(), juce::dontSendNotification);
    polyToggle.onClick = [this]
    {
        osc.setPolyMode (polyToggle.getToggleState());
        updateSize(); // phaseSlider's own visibility depends on this same state -- see layoutExtraContent()
    };
    addChildComponent (polyToggle); // added, but hidden until MIDI-follow is on -- see layoutExtraContent()

    phaseSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    phaseSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    phaseSlider.setRange (0.0, 1.0, 0.001);
    phaseSlider.setTooltip ("Starting phase for a freshly-triggered Poly voice, 0..1 around one cycle -- see OscillatorNode.h's own comment on Phase for what this is actually for.");
    phaseSlider.setValue (osc.phaseInput.constantValue.load(), juce::dontSendNotification);
    phaseSlider.onValueChange = [this] { osc.phaseInput.constantValue = (float) phaseSlider.getValue(); };
    addChildComponent (phaseSlider); // added, but hidden until Poly is actually on -- see layoutExtraContent()

    followLiveTempoToggle.setButtonText ("Live tempo");
    followLiveTempoToggle.setToggleState (osc.getFollowLiveTempo(), juce::dontSendNotification);
    followLiveTempoToggle.onClick = [this]
    {
        osc.setFollowLiveTempo (followLiveTempoToggle.getToggleState());
    };
    addChildComponent (followLiveTempoToggle); // hidden until BPM mode is selected -- see layoutExtraContent()

    syncStraightButton.setClickingTogglesState (true);
    syncStraightButton.setToggleState (osc.getSyncStraight(), juce::dontSendNotification);
    syncStraightButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4fa3e0));
    syncStraightButton.onClick = [this]
    {
        // Never allow every family to be off at once -- the step list
        // would be empty and the slider would have nothing to show. If
        // this click would do that, revert it rather than silently
        // falling back to some other family lighting up instead.
        if (! syncStraightButton.getToggleState() && ! syncTripletButton.getToggleState() && ! syncDottedButton.getToggleState())
            syncStraightButton.setToggleState (true, juce::dontSendNotification);

        osc.setSyncStraight (syncStraightButton.getToggleState());
        if (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::bpm)
            rebuildSteps (false);
    };
    addChildComponent (syncStraightButton); // hidden until BPM mode is selected -- see layoutExtraContent()

    syncTripletButton.setClickingTogglesState (true);
    syncTripletButton.setToggleState (osc.getSyncTriplet(), juce::dontSendNotification);
    syncTripletButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4fa3e0));
    syncTripletButton.onClick = [this]
    {
        if (! syncStraightButton.getToggleState() && ! syncTripletButton.getToggleState() && ! syncDottedButton.getToggleState())
            syncTripletButton.setToggleState (true, juce::dontSendNotification);

        osc.setSyncTriplet (syncTripletButton.getToggleState());
        if (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::bpm)
            rebuildSteps (false);
    };
    addChildComponent (syncTripletButton);

    syncDottedButton.setClickingTogglesState (true);
    syncDottedButton.setToggleState (osc.getSyncDotted(), juce::dontSendNotification);
    syncDottedButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4fa3e0));
    syncDottedButton.onClick = [this]
    {
        if (! syncStraightButton.getToggleState() && ! syncTripletButton.getToggleState() && ! syncDottedButton.getToggleState())
            syncDottedButton.setToggleState (true, juce::dontSendNotification);

        osc.setSyncDotted (syncDottedButton.getToggleState());
        if (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::bpm)
            rebuildSteps (false);
    };
    addChildComponent (syncDottedButton);

    applyFrequencyModeToSlider(); // sets up freqSlider correctly for the starting mode

    updateSize();
}

OscillatorNodeComponent::~OscillatorNodeComponent()
{
    stopTimer();
}

void OscillatorNodeComponent::timerCallback()
{
    if (osc.getFrequencyMode() != gallium::OscillatorNode::FrequencyMode::bpm)
    {
        stopTimer();
        return;
    }

    if (freqSlider.isMouseButtonDown())
        return; // don't fight an active drag gesture

    const double targetLength = gallium::TempoSync::lengthInQuarterNotesFromFrequencyHz (
        osc.getLastKnownBpm(), (double) osc.getLastEffectiveFrequencyHz());
    const int nearest = gallium::TempoSync::findNearestStepIndex (currentSteps, targetLength);

    if (nearest >= 0)
        freqSlider.setValue ((double) nearest, juce::dontSendNotification);
}

void OscillatorNodeComponent::rebuildSteps (bool deriveAnchorFromConstantValue)
{
    currentSteps = gallium::TempoSync::collectLabeledSteps (
        osc.getSyncStraight(), osc.getSyncTriplet(), osc.getSyncDotted());

    const int numSteps = (int) currentSteps.size();
    if (numSteps <= 0)
        return; // shouldn't normally happen -- the sync buttons refuse to leave all three off -- but a text-mode edit could still produce this; leave the slider as it was rather than set an invalid range.

    freqSlider.setRange (0.0, (double) (numSteps - 1), 1.0);

    // Reposition on whichever step is nearest the relevant target -- the
    // node's *current constant Hz value* when freshly entering BPM mode
    // (deriveAnchorFromConstantValue), or its *existing anchor* when just
    // reacting to a sync family toggle change (the anchor is what's
    // actually driving the sound by then; the constant Hz value isn't
    // kept in sync with it -- see OscillatorNode.h) -- not a raw index
    // clamp, so the display and the DSP's own anchor always agree.
    const double targetLength = deriveAnchorFromConstantValue
        ? gallium::TempoSync::lengthInQuarterNotesFromFrequencyHz (
              osc.getLastKnownBpm(), (double) osc.frequencyInput.constantValue.load())
        : osc.getAnchoredLength();

    const int nearest = gallium::TempoSync::findNearestStepIndex (currentSteps, targetLength);
    const int chosen = nearest >= 0 ? nearest : 0;

    freqSlider.setValue ((double) chosen, juce::dontSendNotification);
    osc.setAnchoredLength (currentSteps[(size_t) chosen].lengthInQuarterNotes);
}

void OscillatorNodeComponent::applyFrequencyModeToSlider()
{
    // Safe to call unconditionally here, unlike forceDetach() (see this
    // class's own comment) -- this only gates whether a *new* macro
    // attachment can start, never touches an existing one, so running it
    // again during this component's own construction (via the call at the
    // bottom of the constructor) can't destroy anything.
    freqSlider.setMacroLinkingAllowed (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz);

    if (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz)
    {
        stopTimer();
        freqSlider.textFromValueFunction = nullptr;
        freqSlider.valueFromTextFunction = nullptr;
        freqSlider.setRange ((double) gallium::OscillatorNode::minHz, (double) gallium::OscillatorNode::maxHz, 0.001);
        freqSlider.setSkewFactorFromMidPoint (440.0);
        freqSlider.setTextValueSuffix (" Hz");
        freqSlider.setValue (osc.frequencyInput.constantValue.load(), juce::dontSendNotification);
        return;
    }

    // BPM mode: the slider becomes a discrete index into currentSteps
    // rather than a continuous Hz control. Its text box shows the step's
    // label (e.g. "1/4 t") instead of a raw number.
    freqSlider.setTextValueSuffix ({});
    freqSlider.textFromValueFunction = [this] (double v) -> juce::String
    {
        const int idx = (int) v;
        return (idx >= 0 && idx < (int) currentSteps.size()) ? currentSteps[(size_t) idx].label : juce::String();
    };
    freqSlider.valueFromTextFunction = [this] (const juce::String& text) -> double
    {
        for (int i = 0; i < (int) currentSteps.size(); ++i)
            if (currentSteps[(size_t) i].label.equalsIgnoreCase (text.trim()))
                return (double) i;
        return freqSlider.getValue(); // unrecognised typed text -- leave unchanged
    };

    rebuildSteps (true); // fresh anchor derived from whatever Hz value is currently in the input
    freqSlider.setSkewFactor (1.0); // linear -- this is now an integer step index, not a skewed Hz range
    startTimerHz (20);
}

void OscillatorNodeComponent::applySliderValueToNode()
{
    if (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz)
    {
        osc.frequencyInput.constantValue = (float) freqSlider.getValue();
        return;
    }

    const int idx = (int) freqSlider.getValue();
    if (idx < 0 || idx >= (int) currentSteps.size())
        return;

    const double length = currentSteps[(size_t) idx].lengthInQuarterNotes;
    osc.setAnchoredLength (length); // the authoritative state driving BPM mode's direct (Live tempo off) computation

    // Also keep the plain constant Hz value in a sensible state -- used
    // as a starting point if the user switches back to Hz mode, and as
    // the raw target the search-based path snaps against when "Live
    // tempo" is on.
    const double freqHz = gallium::TempoSync::frequencyHzFromLengthInQuarterNotes (osc.getLastKnownBpm(), length);
    if (freqHz > 0.0)
        osc.frequencyInput.constantValue = (float) freqHz;
}

int OscillatorNodeComponent::getExtraContentHeight() const
{
    int height = 8 + 22 + 6   // frequency mode toggle
                + 22 + 6      // frequency slider
                + 22 + 6      // waveform combo
                + 20 + 6;     // midi toggle

    if (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz)
        height += 22 + 6; // detune slider -- see detuneSlider's own comment on why Hz-only

    if (osc.frequencyInput.mode.load() == gallium::InputSourceMode::midi)
    {
        height += 20 + 6; // poly toggle

        if (osc.getPolyMode())
            height += 22 + 6; // phase slider -- see phaseSlider's own comment on why Poly-only
    }

    if (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::bpm)
        height += 20 + 6      // "Live tempo" checkbox
                + 22 + 6;     // sync family toggle row

    return height;
}

void OscillatorNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);

    freqModeToggle.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);

    freqSlider.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);

    const bool hzMode = osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz;
    detuneSlider.setVisible (hzMode);
    if (hzMode)
    {
        detuneSlider.setBounds (area.removeFromTop (22));
        area.removeFromTop (6);
    }

    waveBox.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);

    midiToggle.setBounds (area.removeFromTop (20));

    const bool midiMode = osc.frequencyInput.mode.load() == gallium::InputSourceMode::midi;
    polyToggle.setVisible (midiMode);
    if (midiMode)
    {
        area.removeFromTop (6);
        polyToggle.setBounds (area.removeFromTop (20));

        const bool polyOn = osc.getPolyMode();
        phaseSlider.setVisible (polyOn);
        if (polyOn)
        {
            area.removeFromTop (6);
            phaseSlider.setBounds (area.removeFromTop (22));
        }
    }
    else
    {
        phaseSlider.setVisible (false);
    }

    const bool bpmMode = osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::bpm;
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
