#include "OscillatorNodeComponent.h"
#include "NodeGraphCanvas.h"

namespace gallium::editor
{

OscillatorNodeComponent::OscillatorNodeComponent (gallium::OscillatorNode& oscillatorNode, MacroLinkController& linkController)
    : NodeComponent (oscillatorNode), osc (oscillatorNode),
      freqSlider (osc.frequencyInput, linkController),
      detuneSlider (osc.detuneInput, linkController),
      startPhaseSlider (osc.startPhaseInput, linkController),
      wavePreview (osc),
      volumeBox (oscillatorNode.volumeInput, linkController)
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
        if (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::bpm)
            osc.chooseNoteLength (osc.getAnchoredLength()); // the user's choice from here on, so it's saved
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
    setSliderCaption (detuneSlider, "Detune");
    detuneSlider.setRange ((double) gallium::OscillatorNode::minDetuneCents, (double) gallium::OscillatorNode::maxDetuneCents, 1.0);
    detuneSlider.setTextValueSuffix (" cents");
    detuneSlider.setValue (osc.detuneInput.constantValue.load(), juce::dontSendNotification);
    detuneSlider.onValueChange = [this] { osc.detuneInput.constantValue = (float) detuneSlider.getValue(); };
    addAndMakeVisible (detuneSlider);

    waveBox.addItem ("Sine", 1);
    waveBox.addItem ("Saw", 2);
    waveBox.addItem ("Square", 3);
    waveBox.addItem ("Triangle", 4);
    waveBox.addItem ("Custom", 5);
    waveBox.setSelectedId ((int) osc.getWaveform() + 1, juce::dontSendNotification);
    waveBox.onChange = [this]
    {
        const auto w = static_cast<gallium::OscillatorNode::Waveform> (waveBox.getSelectedId() - 1);
        if (w == gallium::OscillatorNode::Waveform::custom && ! osc.hasCustomWave())
        {
            // No custom shape yet: open the editor, starting from the shape it had.
            waveBox.setSelectedId ((int) osc.getWaveform() + 1, juce::dontSendNotification);
            openWaveEditor();
            return;
        }
        osc.setWaveform (w);
    };
    addAndMakeVisible (waveBox);

    wavePreview.onClick = [this] { openWaveEditor(); };
    addAndMakeVisible (wavePreview);
    addChildComponent (volumeBox); // shows itself

    // Wired to a MIDI In, the note sets the frequency: the slider steps
    // aside, and Poly appears. Wiring changes from the canvas, so watch for it.
    playsMidi = isPlayingMidi();
    startPhaseShown = needsStartPhase();
    freqSlider.setOverridden (playsMidi);
    if (playsMidi && osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz)
        setSliderCaption (freqSlider, "Freq (set by MIDI)");
    wiringWatch.startTimerHz (8);

    polyToggle.setButtonText ("Poly");
    polyToggle.setTooltip ("Play chords: each key gets its own voice (up to 8). Off, it plays one note at a time.");
    polyToggle.setToggleState (osc.getPolyMode(), juce::dontSendNotification);
    polyToggle.onClick = [this]
    {
        osc.setPolyMode (polyToggle.getToggleState());
        startPhaseShown = needsStartPhase();
        updateSize(); // startPhaseSlider's own visibility depends on this same state -- see layoutExtraContent()
    };
    addChildComponent (polyToggle); // added, but hidden until MIDI-follow is on -- see layoutExtraContent()

    startPhaseSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    startPhaseSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    setSliderCaption (startPhaseSlider, "Start Phase");
    startPhaseSlider.setRange (0.0, 1.0, 0.001);
    startPhaseSlider.setTooltip ("Where in its cycle each new note starts, from 0 to 1 (one whole cycle)");
    startPhaseSlider.setValue (osc.startPhaseInput.constantValue.load(), juce::dontSendNotification);
    startPhaseSlider.onValueChange = [this] { osc.startPhaseInput.constantValue = (float) startPhaseSlider.getValue(); };
    addChildComponent (startPhaseSlider); // added, but hidden until Poly is actually on -- see layoutExtraContent()

    followLiveTempoToggle.setButtonText ("Live tempo");
    followLiveTempoToggle.setToggleState (osc.getFollowLiveTempo(), juce::dontSendNotification);
    followLiveTempoToggle.onClick = [this]
    {
        osc.setFollowLiveTempo (followLiveTempoToggle.getToggleState());
    };
    addChildComponent (followLiveTempoToggle); // hidden until BPM mode is selected -- see layoutExtraContent()

    syncStraightButton.setClickingTogglesState (true);
    syncStraightButton.setToggleState (osc.getSyncStraight(), juce::dontSendNotification);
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

    // Not played yet (or, in a voice box, no note yet): its last rate means
    // nothing, so keep the step it shows.
    if (! osc.hasRunOnce())
        return;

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
    const double targetLength = deriveAnchorFromConstantValue && ! osc.isNoteLengthChosen()
        ? gallium::TempoSync::lengthInQuarterNotesFromFrequencyHz (
              osc.getLastKnownBpm(), (double) osc.frequencyInput.constantValue.load())
        : osc.getAnchoredLength();

    const int nearest = gallium::TempoSync::findNearestStepIndex (currentSteps, targetLength);
    const int chosen = nearest >= 0 ? nearest : 0;

    freqSlider.setValue ((double) chosen, juce::dontSendNotification);
    if (! (osc.isNoteLengthChosen() && gallium::TempoSync::isOwnLength (targetLength))) // a length of its own stays as it is
        osc.setAnchoredLength (currentSteps[(size_t) chosen].lengthInQuarterNotes);
    freqSlider.updateText();
}

void OscillatorNodeComponent::applyFrequencyModeToSlider()
{
    // Safe to call unconditionally here, unlike forceDetach() (see this
    // class's own comment) -- this only gates whether a *new* macro
    // attachment can start, never touches an existing one, so running it
    // again during this component's own construction (via the call at the
    // bottom of the constructor) can't destroy anything.
    freqSlider.setMacroLinkingAllowed (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz);
    setSliderCaption (freqSlider, osc.getFrequencyMode() != gallium::OscillatorNode::FrequencyMode::hz ? "Rate"
                                  : isPlayingMidi() ? "Freq (set by MIDI)" : "Freq");

    if (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz)
    {
        stopTimer();
        freqSlider.setTooltip ({});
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
    freqSlider.setTooltip ("How long one cycle lasts. You can also type any length into the box, like 5/16 or 7/8.");
    freqSlider.setTextValueSuffix ({});
    freqSlider.textFromValueFunction = [this] (double v) -> juce::String
    {
        const int idx = (int) v;
        if (const double own = osc.getAnchoredLength(); gallium::TempoSync::isOwnLength (own)
                                                         && idx == gallium::TempoSync::findNearestStepIndex (currentSteps, own))
            return gallium::TempoSync::lengthToText (own); // typed in: "5/16"
        return (idx >= 0 && idx < (int) currentSteps.size()) ? currentSteps[(size_t) idx].label : juce::String();
    };
    freqSlider.valueFromTextFunction = [this] (const juce::String& text) -> double
    {
        // Any length at all: one that isn't a step ("5/16") is kept as it is,
        // with the slider on the step nearest it.
        const double typed = gallium::TempoSync::lengthFromText (text);
        if (typed <= 0.0)
            return freqSlider.getValue(); // not a length: leave it unchanged
        if (gallium::TempoSync::isOwnLength (typed))
        {
            typedLength = typed;
            osc.chooseNoteLength (typed);
        }
        return (double) juce::jmax (0, gallium::TempoSync::findNearestStepIndex (currentSteps, typed));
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

    // The step the slider is on -- unless that's only where a length just typed in put it.
    const bool justTyped = typedLength > 0.0 && idx == gallium::TempoSync::findNearestStepIndex (currentSteps, typedLength);
    const double length = justTyped ? typedLength : currentSteps[(size_t) idx].lengthInQuarterNotes;
    typedLength = 0.0;
    osc.chooseNoteLength (length); // the authoritative state driving BPM mode's direct (Live tempo off) computation

    // Also keep the plain constant Hz value in a sensible state -- used
    // as a starting point if the user switches back to Hz mode, and as
    // the raw target the search-based path snaps against when "Live
    // tempo" is on.
    const double freqHz = gallium::TempoSync::frequencyHzFromLengthInQuarterNotes (osc.getLastKnownBpm(), length);
    if (freqHz > 0.0)
        osc.frequencyInput.constantValue = (float) freqHz;
}

bool OscillatorNodeComponent::isPlayingMidi() const
{
    return osc.midiInput.mode.load() == gallium::InputSourceMode::connection
        || osc.frequencyInput.mode.load() == gallium::InputSourceMode::midi; // a patch from before MIDI sockets
}

bool OscillatorNodeComponent::needsStartPhase() const
{
    return (isPlayingMidi() && osc.getPolyMode()) || osc.startPhaseInput.mode.load() != gallium::InputSourceMode::constant;
}

int OscillatorNodeComponent::getInputRow (int index) const
{
    // Start Phase is the last of the inputs, but Volume goes at the bottom.
    const int last = (int) osc.inputs.size() - 1;
    if (! startPhaseShown || index < last - 1)
        return index;
    return index == last ? last - 1 : last;
}

void OscillatorNodeComponent::checkWiring()
{
    const bool now = isPlayingMidi(), startPhase = needsStartPhase();
    if (now == playsMidi && startPhase == startPhaseShown)
        return;
    startPhaseShown = startPhase;
    if (std::exchange (playsMidi, now) != now)
    {
        freqSlider.setOverridden (now);
        if (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz)
            setSliderCaption (freqSlider, now ? "Freq (set by MIDI)" : "Freq");
    }
    updateSize(); // Poly shows only while it plays MIDI
}

int OscillatorNodeComponent::getExtraContentHeight() const
{
    int height = 8 + 22 + 6   // frequency mode toggle
                + sliderRowHeight + 6 // frequency slider
                + 22 + 6;     // waveform combo

    if (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz)
        height += sliderRowHeight + 6; // detune slider -- see detuneSlider's own comment on why Hz-only

    if (isPlayingMidi())
    {
        height += 20 + 6; // poly toggle

        if (osc.getPolyMode())
            height += sliderRowHeight + 6; // phase slider -- see startPhaseSlider's own comment on why Poly-only
    }

    if (osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::bpm)
        height += 20 + 6      // "Live tempo" checkbox
                + 22 + 6;     // sync family toggle row

    return height;
}

void OscillatorNodeComponent::openWaveEditor()
{
    auto* canvas = dynamic_cast<NodeGraphCanvas*> (getParentComponent());
    if (canvas == nullptr)
        return;

    std::weak_ptr<gallium::Node> self;
    for (auto& n : canvas->getGraph().getNodes())
        if (n.get() == &osc)
            self = n;

    auto panel = std::make_unique<WaveEditorPanel> (self,
        [safe = juce::Component::SafePointer<OscillatorNodeComponent> (this)]
        {
            if (safe != nullptr)
                safe->waveBox.setSelectedId ((int) gallium::OscillatorNode::Waveform::custom + 1, juce::dontSendNotification);
        });

    // Inside the plugin window, pointing at the preview (in that window's
    // coordinates -- the canvas is zoomed by a transform).
    auto* top = getTopLevelComponent();
    const auto target = top->getLocalArea (nullptr, wavePreview.localAreaToGlobal (wavePreview.getLocalBounds()));
    juce::CallOutBox::launchAsynchronously (std::move (panel), target, top);
}

void OscillatorNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    // The waveform's picture sits beside the input sockets, below Out, in
    // space the node already has -- row 1 to the last (Frequency to Volume),
    // right of their names.
    for (int i = 0; i < (int) osc.inputs.size(); ++i)
        if (osc.inputs[(size_t) i].get() == &osc.volumeInput)
        {
            const auto row = getPortRowArea (getInputRow (i));
            wavePreview.setBounds (getPortRowArea (1).getUnion (row).withTrimmedLeft (juce::jmax (92, getWidth() / 2))
                                       .withTrimmedRight (10).reduced (0, 2));
            volumeBox.setBounds (row.withX (59).withWidth (34).withSizeKeepingCentre (34, PortNumberBox::height));
        }

    area.reduce (8, 6);

    freqModeToggle.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);

    freqSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);

    const bool hzMode = osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz;
    detuneSlider.setVisible (hzMode);
    if (hzMode)
    {
        detuneSlider.setBounds (area.removeFromTop (sliderRowHeight));
        area.removeFromTop (6);
    }

    waveBox.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);

    const bool midiMode = isPlayingMidi();
    polyToggle.setVisible (midiMode);
    if (midiMode)
    {
        polyToggle.setBounds (area.removeFromTop (20));

        const bool polyOn = osc.getPolyMode();
        startPhaseSlider.setVisible (polyOn);
        if (polyOn)
        {
            area.removeFromTop (6);
            startPhaseSlider.setBounds (area.removeFromTop (sliderRowHeight));
        }
    }
    else
    {
        startPhaseSlider.setVisible (false);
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
