#include "OscillatorNodeComponent.h"
#include "NodeGraphCanvas.h"
#include "ValueFormat.h"
#include "WavetableBrowser.h"
#include "../Nodes/SamplerNode.h"

namespace gallium::editor
{

OscillatorNodeComponent::OscillatorNodeComponent (gallium::OscillatorNode& oscillatorNode, MacroLinkController& linkController, const NodeComponentContext& nodeContext)
    : NodeComponent (oscillatorNode), osc (oscillatorNode), context (nodeContext),
      freqSlider (osc.frequencyInput, linkController),
      detuneSlider (osc.detuneInput, linkController),
      wavePreview (osc),
      volumeBox (oscillatorNode.volumeInput, linkController),
      tableView (osc),
      positionSlider (osc.tablePositionInput, linkController),
      blendSlider (osc.tableBlendInput, linkController),
      startPhaseSlider (osc.startPhaseInput, linkController),
      spreadSlider (osc.spreadInput, linkController),
      widthSlider (osc.widthInput, linkController),
      blendCopiesSlider (osc.blendInput, linkController),
      phaseSpreadSlider (osc.phaseSpreadInput, linkController),
      tableSpreadSlider (osc.tableSpreadInput, linkController)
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
        checkWiring(); // Unison is only for sound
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
    waveBox.addItem ("Wavetable", 6);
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
        if (w == gallium::OscillatorNode::Waveform::wavetable && ! osc.hasTable())
            osc.setTable (gallium::wavetables::defaultName(), false);
        osc.setWaveform (w);
        checkWiring(); // the wavetable's own controls come and go
        wavePreview.refresh();
    };
    addAndMakeVisible (waveBox);

    wavePreview.onClick = [this] { openWaveEditor(); };
    addAndMakeVisible (wavePreview);
    addChildComponent (volumeBox); // shows itself

    tableBox.setTooltip ("Choose a wavetable: built in, your own, or from a pack");
    tableBox.onOpen = [this] { openTableBrowser(); };
    addChildComponent (tableBox);
    previousTable.getProperties().set ("icon", "previous");
    nextTable.getProperties().set ("icon", "next");
    previousTable.setTooltip ("The wavetable before this one");
    nextTable.setTooltip ("The next wavetable");
    previousTable.onClick = [this] { WavetableBrowser::step (osc, false); refreshTable(); };
    nextTable.onClick = [this] { WavetableBrowser::step (osc, true); refreshTable(); };
    addChildComponent (previousTable);
    addChildComponent (nextTable);
    tableView.onEdit = [this] { openWaveEditor(); };
    tableView.onDrag = [this] (float position) { positionSlider.setValue (position); };
    tableView.onFind = [this] { chooseTableFile ("Find " + gallium::sounds::Reference::fromString (osc.getTableName(), osc.isTableInPack()).getFileName()); };
    addChildComponent (tableView);

    const auto percentToText = [] (double v) { return valueformat::number (v * 100.0, v > 0.0 && v < 1.0 ? 1 : 0) + "%"; };
    const auto textToPercent = [] (const juce::String& text) { return text.getDoubleValue() / 100.0; };
    for (auto* slider : { &positionSlider, &blendSlider })
    {
        slider->setSliderStyle (juce::Slider::LinearHorizontal);
        slider->setTextBoxStyle (juce::Slider::TextBoxLeft, false, 44, 20); // side by side
        slider->setRange (0.0, 1.0, 0.001);
        slider->textFromValueFunction = percentToText;
        slider->valueFromTextFunction = textToPercent;
        addChildComponent (slider);
    }
    setSliderCaption (positionSlider, "WT Position");
    positionSlider.setTooltip ("Which of the wavetable's waves plays: 0% is the first and 100% the last. Move it while a note sounds");
    positionSlider.setValue (osc.tablePositionInput.constantValue.load(), juce::dontSendNotification);
    positionSlider.updateText();
    positionSlider.onValueChange = [this] { osc.tablePositionInput.constantValue = (float) positionSlider.getValue(); };
    setSliderCaption (blendSlider, "WT Blend");
    blendSlider.setTooltip ("How it goes from one wave to the next. At 100% each blends into the next, at 0% it jumps from wave to wave");
    blendSlider.setValue (osc.tableBlendInput.constantValue.load(), juce::dontSendNotification);
    blendSlider.updateText();
    blendSlider.onValueChange = [this] { osc.tableBlendInput.constantValue = (float) blendSlider.getValue(); };

    // Wired to a MIDI In, the note sets the frequency: the slider steps
    // aside, and Poly appears. Wiring changes from the canvas, so watch for it.
    playsMidi = isPlayingMidi();
    startPhaseShown = needsStartPhase();
    checkWiring();
    freqSlider.setOverridden (playsMidi);
    if (playsMidi && osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz)
        setSliderCaption (freqSlider, "Freq (set by MIDI)");
    wiringWatch.startTimerHz (8);

    polyToggle.setButtonText ("Poly");
    polyToggle.setTooltip ("Play chords: each key gets its own voice. Off, it plays one note at a time.");
    polyToggle.setToggleState (osc.getPolyMode(), juce::dontSendNotification);
    polyToggle.onClick = [this]
    {
        osc.setPolyMode (polyToggle.getToggleState());
        startPhaseShown = needsStartPhase();
        updateSize(); // startPhaseSlider's own visibility depends on this same state -- see layoutExtraContent()
    };
    addChildComponent (polyToggle); // added, but hidden until MIDI-follow is on -- see layoutExtraContent()
    addChildComponent (voicesBox);

    startPhaseSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    startPhaseSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    setSliderCaption (startPhaseSlider, "Start Phase");
    startPhaseSlider.setRange (0.0, 1.0, 0.001);
    startPhaseSlider.setTooltip ("Where in its cycle each new note starts, from 0 to 1 (one whole cycle)");
    startPhaseSlider.setValue (osc.startPhaseInput.constantValue.load(), juce::dontSendNotification);
    startPhaseSlider.onValueChange = [this] { osc.startPhaseInput.constantValue = (float) startPhaseSlider.getValue(); };
    addChildComponent (startPhaseSlider); // added, but hidden until Poly is actually on -- see layoutExtraContent()

    unisonToggle.setButtonText ("Unison");
    unisonToggle.setTooltip ("Play each note as several copies of itself, a little out of tune with each other and spread from left to right");
    unisonToggle.setToggleState (osc.getUnison() > 1, juce::dontSendNotification);
    if (osc.getUnison() > 1)
        unisonCopies = osc.getUnison();
    unisonToggle.onClick = [this]
    {
        osc.setUnison (unisonToggle.getToggleState() ? unisonCopies : 1);
        checkWiring();
    };
    addChildComponent (unisonToggle);

    fullToggle.setButtonText ("Full");
    fullToggle.setTooltip ("Go all the way from -1 to 1, to move other things with: through a Range, from its Min to its Max. Without this it's only as loud as a sound, about a fifth of that");
    fullToggle.setToggleState (osc.isFullRange(), juce::dontSendNotification);
    fullToggle.onClick = [this] { osc.setFullRange (fullToggle.getToggleState()); };
    addChildComponent (fullToggle);
    copiesBox.setTooltip ("How many copies of each note there are, up to 16. Click to type, or drag up and down");
    addChildComponent (copiesBox);

    const auto setUp = [this] (MacroLinkableSlider& slider, gallium::InputPort& port, const char* caption, const char* tooltip)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 44, 20);
        setSliderCaption (slider, caption);
        slider.setTooltip (tooltip);
        slider.setValue (port.constantValue.load(), juce::dontSendNotification);
        slider.updateText();
        slider.onValueChange = [this, &slider, &port]
        {
            port.constantValue = (float) slider.getValue();
            showCopies();
        };
        addChildComponent (slider);
    };
    spreadSlider.setRange (0.0, 200.0, 0.1);
    spreadSlider.setSkewFactorFromMidPoint (25.0);
    spreadSlider.setTextValueSuffix (" ct");
    for (auto* slider : { &widthSlider, &blendCopiesSlider, &phaseSpreadSlider, &tableSpreadSlider })
    {
        slider->setRange (0.0, 1.0, 0.001);
        slider->textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
        slider->valueFromTextFunction = textToPercent;
    }
    setUp (spreadSlider, osc.spreadInput, "Spread", "How far out of tune the furthest copies are, in cents: hundredths of a semitone");
    setUp (widthSlider, osc.widthInput, "Width", "How far apart the copies are from left to right. At 0% they're all in the middle");
    setUp (blendCopiesSlider, osc.blendInput, "Blend", "How loud the copies are next to the one in the middle");
    setUp (phaseSpreadSlider, osc.phaseSpreadInput, "Phase Spread", "Where the copies start. At 100% each starts somewhere of its own, new for every note. At 0% they start together, with a punch");
    setUp (tableSpreadSlider, osc.tableSpreadInput, "WT Spread", "How far apart the copies are in the wavetable, so that each has a tone of its own");

    spacingBox.addItemList ({ "Smooth", "Even", "Close", "Random" }, 1);
    spacingBox.setTooltip ("How far apart in pitch the copies are. Smooth: unevenly, so they shimmer without pulsing. Even: in equal steps, which pulses. "
                           "Close: most of them near the note. Random: new for every note");
    spacingBox.setSelectedId ((int) osc.getSpacing() + 1, juce::dontSendNotification);
    spacingBox.onChange = [this] { osc.setSpacing ((gallium::Unison::Spacing) (spacingBox.getSelectedId() - 1)); showCopies(); };
    addChildComponent (spacingBox);
    stackBox.addItemList ({ "All at one pitch", "Octave up", "Octave up and a fifth", "Two octaves up", "Octave below" }, 1);
    stackBox.setTooltip ("Puts some of the copies in other octaves, or a fifth up");
    stackBox.setSelectedId ((int) osc.getStack() + 1, juce::dontSendNotification);
    stackBox.onChange = [this] { osc.setStack ((gallium::Unison::Stack) (stackBox.getSelectedId() - 1)); showCopies(); };
    addChildComponent (stackBox);

    moreButton.onClick = [this]
    {
        osc.showsMore = ! moreShown;
        checkWiring();
    };
    addChildComponent (moreButton);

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

bool OscillatorNodeComponent::isInputShown (int index) const
{
    if (! juce::isPositiveAndBelow (index, (int) osc.inputs.size()))
        return false;
    const auto* in = osc.inputs[(size_t) index].get();
    const auto unison = unisonInputs();
    for (size_t i = 0; i < unison.size(); ++i)
        if (in == unison[i])
            return ((unisonSocketsShown >> i) & 1) != 0;
    return in == &osc.startPhaseInput ? startPhaseShown : in == &osc.tablePositionInput ? positionShown : in == &osc.tableBlendInput ? blendShown : true;
}

bool OscillatorNodeComponent::canHaveUnison() const
{
    return osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz; // an LFO has no use for it
}

int OscillatorNodeComponent::wiredUnisonSockets() const
{
    int wired = 0;
    const auto unison = unisonInputs();
    for (size_t i = 0; i < unison.size(); ++i)
        wired |= unison[i]->mode.load() == gallium::InputSourceMode::connection ? 1 << i : 0;
    return wired;
}

int OscillatorNodeComponent::getVisibleInputCount() const
{
    int shown = 0;
    for (int i = 0; i < (int) osc.inputs.size(); ++i)
        shown += isInputShown (i) ? 1 : 0;
    return shown;
}

int OscillatorNodeComponent::getInputRow (int index) const
{
    // Volume goes at the bottom, below those that aren't always there.
    int row = 0;
    const bool isVolume = osc.inputs[(size_t) index].get() == &osc.volumeInput;
    for (int i = 0; i < (int) osc.inputs.size(); ++i)
        if (isInputShown (i) && i != index && (isVolume || (i < index && osc.inputs[(size_t) i].get() != &osc.volumeInput)))
            ++row;
    return row;
}

void OscillatorNodeComponent::showCopies()
{
    wavePreview.refresh();
    if (tableShown)
        tableView.refresh();
}

void OscillatorNodeComponent::checkWiring()
{
    const auto isWired = [] (const gallium::InputPort& in) { return in.mode.load() == gallium::InputSourceMode::connection; };
    const bool now = isPlayingMidi(), startPhase = needsStartPhase();
    const bool table = osc.getWaveform() == gallium::OscillatorNode::Waveform::wavetable;
    const bool position = table || isWired (osc.tablePositionInput), blend = isWired (osc.tableBlendInput);
    const bool unison = osc.getUnison() > 1 && canHaveUnison();
    const int unisonSockets = wiredUnisonSockets();
    // Open to start with if any of it's been changed. Then it's up to you: putting one back doesn't close it.
    if (unison && ! osc.showsMore.has_value() && osc.usesMoreUnison())
        osc.showsMore = true;
    const bool more = unison && osc.showsMore.value_or (false);
    if (table)
        refreshTable();
    unisonToggle.setToggleState (osc.getUnison() > 1, juce::dontSendNotification);
    if (unison)
        copiesBox.showNumber();
    if (waveBox.getSelectedId() != (int) osc.getWaveform() + 1)
        waveBox.setSelectedId ((int) osc.getWaveform() + 1, juce::dontSendNotification);
    if (now == playsMidi && startPhase == startPhaseShown && table == tableShown && position == positionShown && blend == blendShown
        && unison == unisonShown && more == moreShown && unisonSockets == unisonSocketsShown)
        return;
    startPhaseShown = startPhase;
    tableShown = table;
    positionShown = position;
    blendShown = blend;
    unisonShown = unison;
    moreShown = more;
    moreButton.setButtonText (juce::String (more ? "Less" : "More") + juce::String::fromUTF8 (more ? "  \xe2\x96\xb4" : "  \xe2\x96\xbe"));
    moreButton.setTooltip (more ? "Shows only how many copies, their Spread and their Width"
                                : "Shows the rest: Blend, Phase Spread, how the copies are spaced, and stacking them in octaves");
    unisonSocketsShown = unisonSockets;
    nodeWidth = table ? 240 : 190; // more to see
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

    if (tableShown)
        height += 22 + 6                    // which wavetable
                + tableViewHeight + 6       // its picture
                + sliderRowHeight + 6;      // where it is in it, and how it moves

    if (unisonShown) // its tick is beside the waveform
    {
        height += 22 + 6 + (sliderRowHeight + 6) * 2; // how many copies, and how far apart
        if (moreShown)
            height += (sliderRowHeight + 6) * 2 + (22 + 6) * 2;
    }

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

std::weak_ptr<gallium::Node> OscillatorNodeComponent::getSharedNode() const
{
    if (const auto* canvas = findParentComponentOfClass<NodeGraphCanvas>())
        for (auto& n : const_cast<NodeGraphCanvas*> (canvas)->getGraph().getNodes())
            if (n.get() == &osc)
                return n;
    return {};
}

void OscillatorNodeComponent::pointBoxAt (std::unique_ptr<juce::Component> content)
{
    // Inside the plugin window, beside the node if there's room (in that
    // window's coordinates -- the canvas is zoomed by a transform).
    auto* top = getTopLevelComponent();
    juce::CallOutBox::launchAsynchronously (std::move (content), top->getLocalArea (nullptr, localAreaToGlobal (getLocalBounds())), top);
}

void OscillatorNodeComponent::openWaveEditor()
{
    const juce::Component::SafePointer<OscillatorNodeComponent> safe (this);
    auto panel = std::make_unique<WaveEditorPanel> (getSharedNode(), [safe]
    {
        if (safe == nullptr)
            return;
        safe->positionSlider.setValue (safe->osc.tablePositionInput.constantValue.load(), juce::dontSendNotification);
        safe->checkWiring();
    });
    panel->onSave = [safe] { if (safe != nullptr) safe->saveTable(); };
    editor = panel.get();
    pointBoxAt (std::move (panel));
}

//==============================================================================
void OscillatorNodeComponent::TableBox::showPopup()
{
    hidePopup(); // it has none of its own
    if (onOpen)
        onOpen();
}

void OscillatorNodeComponent::refreshTable()
{
    if (const auto name = WavetableBrowser::displayName (osc); name != shownTable)
    {
        shownTable = name;
        tableBox.setText (name, juce::dontSendNotification);
    }
    tableView.refresh();
    wavePreview.refresh();
}

void OscillatorNodeComponent::openTableBrowser()
{
    const juce::Component::SafePointer<OscillatorNodeComponent> safe (this);
    WavetableBrowser::Host host;
    host.oscillator = getSharedNode();
    host.onLoaded = [safe] { if (safe != nullptr) safe->refreshTable(); };
    host.chooseFile = [safe] { if (safe != nullptr) safe->chooseTableFile ("Load a wavetable, or a sound to make one from..."); };
    host.getSamplers = [safe]
    {
        std::vector<std::pair<juce::String, std::shared_ptr<const gallium::sounds::Audio>>> found;
        if (safe == nullptr)
            return found;
        if (auto* canvas = safe->findParentComponentOfClass<NodeGraphCanvas>())
            for (const auto& n : canvas->getGraph().getNodes())
                if (const auto* sampler = dynamic_cast<const gallium::SamplerNode*> (n.get()); sampler != nullptr && sampler->hasLoadedSample())
                {
                    const auto file = gallium::sounds::Reference::fromString (sampler->getSoundName(), sampler->isSoundInPack()).getFileName();
                    found.emplace_back (file.isNotEmpty() ? file.upToLastOccurrenceOf (".", false, false)
                                            : sampler->getBuiltInName().isNotEmpty() ? sampler->getBuiltInName() : juce::String ("Recording"), sampler->getCurrentSample());
                }
        return found;
    };
    auto panel = std::make_unique<WavetableBrowser> (std::move (host));
    browser = panel.get();
    pointBoxAt (std::move (panel));
}

void OscillatorNodeComponent::chooseTableFile (const juce::String& title)
{
    static juce::File lastFolder;
    fileChooser = std::make_unique<juce::FileChooser> (title, lastFolder, gallium::sounds::filePatterns());
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<OscillatorNodeComponent> (this)] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (safe == nullptr || file == juce::File())
            return;
        lastFolder = file.getParentDirectory();
        const bool wasMissing = safe->osc.isTableMissing();
        bool worked = false;
        const auto message = WavetableBrowser::loadFile (safe->osc, file, worked);
        safe->refreshTable();

        auto* canvas = safe->findParentComponentOfClass<NodeGraphCanvas>();
        if (safe->browser != nullptr)
            safe->browser->tell (message, worked);
        else if (! worked && canvas != nullptr && canvas->onError)
            canvas->onError ("Couldn't load " + file.getFileName(), message);
        if (wasMissing && worked && canvas != nullptr)
            canvas->findMissingIn (file.getParentDirectory()); // last: it can make this component again
    });
}

void OscillatorNodeComponent::saveTable()
{
    const auto folder = gallium::sounds::folder (gallium::sounds::Kind::wavetable);
    folder.createDirectory();
    fileChooser = std::make_unique<juce::FileChooser> ("Save this wavetable as...",
                                                       folder.getNonexistentChildFile (WavetableBrowser::displayName (osc), ".wav", false), "*.wav");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe = juce::Component::SafePointer<OscillatorNodeComponent> (this)] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (safe == nullptr || file == juce::File())
            return;
        if (! file.hasFileExtension ("wav"))
            file = file.getSiblingFile (file.getFileName() + ".wav");

        const auto table = safe->osc.getTable();
        if (table == nullptr)
            return;
        const auto contents = gallium::wavetables::toWav (table->getWave (0), table->getNumWaves());
        const bool saved = file.replaceWithData (contents.getData(), contents.getSize()) && safe->osc.loadTable (file);
        safe->refreshTable();
        const auto message = saved ? "Saved " + file.getFileName() + "." : file.getFileName() + " couldn't be saved there.";
        if (safe->editor != nullptr)
            safe->editor->tell (message);
        else if (auto* canvas = safe->findParentComponentOfClass<NodeGraphCanvas>(); ! saved && canvas != nullptr && canvas->onError)
            canvas->onError ("Couldn't save the wavetable", message);
    });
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

    {
        auto row = area.removeFromTop (22);
        auto& beside = canHaveUnison() ? unisonToggle : fullToggle;
        unisonToggle.setVisible (&beside == &unisonToggle);
        fullToggle.setVisible (&beside == &fullToggle);
        beside.setBounds (row.removeFromRight (canHaveUnison() ? 70 : 52));
        row.removeFromRight (4);
        waveBox.setBounds (row);
        area.removeFromTop (6);
    }

    const auto twoInARow = [&area] (int height, juce::Component& first, juce::Component& second)
    {
        auto row = area.removeFromTop (height);
        first.setBounds (row.removeFromLeft ((row.getWidth() - 8) / 2));
        second.setBounds (row.withTrimmedLeft (8));
        area.removeFromTop (6);
    };

    for (auto* c : std::initializer_list<juce::Component*> { &tableBox, &previousTable, &nextTable, &tableView, &positionSlider, &blendSlider })
        c->setVisible (tableShown);
    if (tableShown)
    {
        auto row = area.removeFromTop (22);
        previousTable.setBounds (row.removeFromLeft (22));
        row.removeFromLeft (4);
        nextTable.setBounds (row.removeFromRight (22));
        row.removeFromRight (4);
        tableBox.setBounds (row);
        area.removeFromTop (6);
        tableView.setBounds (area.removeFromTop (tableViewHeight));
        area.removeFromTop (6);
        twoInARow (sliderRowHeight, positionSlider, blendSlider);
    }

    for (auto* c : std::initializer_list<juce::Component*> { &copiesBox, &moreButton, &spreadSlider, &widthSlider })
        c->setVisible (unisonShown);
    for (auto* c : std::initializer_list<juce::Component*> { &spacingBox, &stackBox, &blendCopiesSlider, &phaseSpreadSlider })
        c->setVisible (moreShown);
    tableSpreadSlider.setVisible (moreShown && tableShown);
    if (unisonShown)
    {
        twoInARow (22, copiesBox, moreButton);
        for (auto* slider : { &spreadSlider, &widthSlider })
        {
            slider->setBounds (area.removeFromTop (sliderRowHeight));
            area.removeFromTop (6);
        }
    }
    if (moreShown)
    {
        const auto aRow = [&area] (juce::Component& slider)
        {
            slider.setBounds (area.removeFromTop (sliderRowHeight));
            area.removeFromTop (6);
        };
        if (tableShown) // one more of them, and room for two in a row
        {
            twoInARow (sliderRowHeight, blendCopiesSlider, phaseSpreadSlider);
            aRow (tableSpreadSlider);
        }
        else
        {
            aRow (blendCopiesSlider);
            aRow (phaseSpreadSlider);
        }
        for (auto* box : { &spacingBox, &stackBox })
        {
            box->setBounds (area.removeFromTop (22));
            area.removeFromTop (6);
        }
    }

    const bool midiMode = isPlayingMidi();
    polyToggle.setVisible (midiMode);
    if (midiMode)
    {
        auto polyRow = area.removeFromTop (20);
        const bool polyOn = osc.getPolyMode();
        voicesBox.setVisible (polyOn);
        if (polyOn)
        {
            voicesBox.setBounds (polyRow.removeFromRight (VoicesBox::width));
            polyRow.removeFromRight (4);
        }
        polyToggle.setBounds (polyRow);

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
        voicesBox.setVisible (false);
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
