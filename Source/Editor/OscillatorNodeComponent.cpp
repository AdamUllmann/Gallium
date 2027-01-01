#include "OscillatorNodeComponent.h"
#include "NodeGraphCanvas.h"
#include "Skin.h"
#include "ValueFormat.h"
#include "WaveIcons.h"
#include "WavetableBrowser.h"
#include "../Graph/WarpEdits.h"
#include "../Nodes/SamplerNode.h"

#include <algorithm>
#include <initializer_list>

namespace gallium::editor
{

namespace
{
    constexpr const char* warpNames[] { "", "Bend", "Sync", "Mirror", "Squeeze", "Steps" };
    static_assert (std::size (warpNames) == gallium::Warps::numModes);
    constexpr int removeWarp = 100;

    juce::String whatWarpDoes (gallium::Warps::Mode mode)
    {
        switch (mode)
        {
            case gallium::Warps::Mode::bend:    return "Bend: pulls the wave in to the middle, above 50%, or pushes it out to the sides, below. At 50% it does nothing";
            case gallium::Warps::Mode::sync:    return "Sync: goes through the wave more than once a cycle, up to 16 times, and starts it again with each. Turn it while a note plays";
            case gallium::Warps::Mode::mirror:  return "Mirror: goes through the wave and then back again";
            case gallium::Warps::Mode::squeeze: return "Squeeze: fits the wave into less of each cycle, with silence after it. It gets thinner";
            case gallium::Warps::Mode::steps:   return "Steps: stops at fewer and fewer places in the wave, like an old games console";
            case gallium::Warps::Mode::none:    break;
        }
        return {};
    }
}

OscillatorNodeComponent::OscillatorNodeComponent (gallium::OscillatorNode& oscillatorNode, MacroLinkController& linkController, const NodeComponentContext& nodeContext)
    : NodeComponent (oscillatorNode), osc (oscillatorNode), context (nodeContext),
      freqSlider (osc.frequencyInput, linkController),
      detuneSlider (osc.detuneInput, linkController),
      volumeSlider (osc.volumeInput, linkController),
      wavePreview (osc),
      tableView (osc),
      positionSlider (osc.tablePositionInput, linkController),
      blendSlider (osc.tableBlendInput, linkController),
      warpLines { { { *osc.warpInputs[0], linkController }, { *osc.warpInputs[1], linkController }, { *osc.warpInputs[2], linkController }, { *osc.warpInputs[3], linkController } } },
      startPhaseSlider (osc.startPhaseInput, linkController),
      spreadSlider (osc.spreadInput, linkController),
      widthSlider (osc.widthInput, linkController),
      blendCopiesSlider (osc.blendInput, linkController),
      phaseSpreadSlider (osc.phaseSpreadInput, linkController),
      tableSpreadSlider (osc.tableSpreadInput, linkController)
{
    frequencyUnit.setSelectedIndex ((int) osc.getFrequencyMode());
    frequencyUnit.onChange = [this] (int newIndex)
    {
        // A genuine user action, unlike applyFrequencyModeToSlider() being
        // called from this component's own constructor below -- see this
        // class's own comment for why forceDetach() belongs specifically
        // here and not inside applyFrequencyModeToSlider() itself.
        freqSlider.forceDetach();
        osc.setFrequencyMode (static_cast<gallium::OscillatorNode::FrequencyMode> (newIndex));
        checkWiring(); // Unison is only for sound
        applyFrequencyModeToSlider();
        if (! isInHz())
            osc.chooseNoteLength (osc.getAnchoredLength()); // the user's choice from here on, so it's saved
        updateSize();
    };
    freqSlider.onValueChange = [this] { applySliderValueToNode(); };
    addSetting (freqSlider, &frequencyUnit);

    // Linear, not skewed -- unlike freqSlider's Hz range, this one is
    // bipolar around 0 (see OscillatorNode.h's own comment on why the
    // range is as wide as +-2400 cents), and JUCE's skew-from-midpoint
    // mechanism is built around a strictly-positive range narrowing
    // toward one end, not a symmetric zero-centred one -- fine adjustment
    // near 0 (the common case) is still available via the text box.
    detuneSlider.setRange ((double) gallium::OscillatorNode::minDetuneCents, (double) gallium::OscillatorNode::maxDetuneCents, 1.0);
    detuneSlider.setTextValueSuffix (" cents");
    detuneSlider.setValue (osc.detuneInput.constantValue.load(), juce::dontSendNotification);
    detuneSlider.onValueChange = [this] { osc.detuneInput.constantValue = (float) detuneSlider.getValue(); };
    addSetting (detuneSlider);

    // How loud it is, or, when it moves something else, how far: any number.
    volumeSlider.setGrowing (100000.0);
    volumeSlider.makeRoomFor (osc.volumeInput.constantValue.load());
    volumeSlider.setValue (osc.volumeInput.constantValue.load(), juce::dontSendNotification);
    volumeSlider.onValueChange = [this] { osc.volumeInput.constantValue = (float) volumeSlider.getValue(); };
    volumeSlider.setTooltip ("How loud it is. Type any number, or drag it: the knob's range grows to fit");
    addSetting (volumeSlider);

    waveButtons.drawPicture = [] (juce::Graphics& g, int wave, juce::Rectangle<float> area, juce::Colour colour) { drawWaveIcon (g, wave, area, colour); };
    waveButtons.setSelectedIndex ((int) osc.getWaveform());
    waveButtons.onChange = [this] (int chosen)
    {
        const auto w = static_cast<gallium::OscillatorNode::Waveform> (chosen);
        if (w == gallium::OscillatorNode::Waveform::custom && ! osc.hasCustomWave())
        {
            // No custom shape yet: open the editor, starting from the shape it had.
            waveButtons.setSelectedIndex ((int) osc.getWaveform());
            openWaveEditor();
            return;
        }
        if (w == gallium::OscillatorNode::Waveform::wavetable && ! osc.hasTable())
            osc.setTable (gallium::wavetables::defaultName(), false);
        osc.setWaveform (w);
        checkWiring(); // the wavetable's own controls come and go
        wavePreview.refresh();
    };
    addAndMakeVisible (waveButtons);

    wavePreview.onClick = [this] { openWaveEditor(); };
    addAndMakeVisible (wavePreview);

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
        slider->setRange (0.0, 1.0, 0.001);
        slider->textFromValueFunction = percentToText;
        slider->valueFromTextFunction = textToPercent;
    }
    positionSlider.setTooltip ("Which of the wavetable's waves plays: 0% is the first and 100% the last. Move it while a note sounds");
    positionSlider.setValue (osc.tablePositionInput.constantValue.load(), juce::dontSendNotification);
    positionSlider.updateText();
    positionSlider.onValueChange = [this] { osc.tablePositionInput.constantValue = (float) positionSlider.getValue(); };
    blendSlider.setTooltip ("How it goes from one wave to the next. At 100% each blends into the next, at 0% it jumps from wave to wave");
    blendSlider.setValue (osc.tableBlendInput.constantValue.load(), juce::dontSendNotification);
    blendSlider.updateText();
    blendSlider.onValueChange = [this] { osc.tableBlendInput.constantValue = (float) blendSlider.getValue(); };

    polyToggle.setButtonText ("Poly");
    polyToggle.setToggleState (osc.getPolyMode(), juce::dontSendNotification);
    polyToggle.onClick = [this]
    {
        osc.setPolyMode (polyToggle.getToggleState());
        startPhaseShown = needsStartPhase();
        updateSize(); // Start Phase comes and goes with it
    };
    addAndMakeVisible (polyToggle);
    voicesBox.setTooltip ("How many notes can sound at once. After that, each new one takes the place of the oldest. Click to type, or drag up and down");
    addChildComponent (voicesBox);

    startPhaseSlider.setRange (0.0, 1.0, 0.001);
    startPhaseSlider.setTooltip ("Where in its cycle each new note starts, from 0 to 1 (one whole cycle)");
    startPhaseSlider.setValue (osc.startPhaseInput.constantValue.load(), juce::dontSendNotification);
    startPhaseSlider.onValueChange = [this] { osc.startPhaseInput.constantValue = (float) startPhaseSlider.getValue(); };
    addSetting (startPhaseSlider);
    addSetting (positionSlider);
    addSetting (blendSlider);

    for (size_t i = 0; i < warpLines.size(); ++i)
    {
        auto& w = warpLines[i];
        for (int m = 1; m < gallium::Warps::numModes; ++m)
            w.kind.addItem (warpNames[m], m);
        w.kind.addSeparator();
        w.kind.addItem ("Remove", removeWarp);
        w.kind.onChange = [this, i] { warpKindChosen ((int) i, warpLines[i].kind.getSelectedId()); };
        w.slider.setRange (0.0, 1.0, 0.001);
        w.slider.textFromValueFunction = [] (double v) { return valueformat::number (v * 100.0, juce::roundToInt (v * 1000.0) % 10 == 0 ? 0 : 1) + "%"; };
        w.slider.valueFromTextFunction = textToPercent;
        w.slider.setValue (osc.warpInputs[i]->constantValue.load(), juce::dontSendNotification);
        w.slider.updateText();
        w.slider.onValueChange = [this, i]
        {
            osc.warpInputs[i]->constantValue = (float) warpLines[i].slider.getValue();
            showCopies();
        };
        w.grip.onDrag = [this, i] (int y, bool isOver) { dragWarp ((int) i, y, isOver); };
        addSetting (w.slider);
        addChildComponent (w.kind);
        addChildComponent (w.grip);
    }
    addWarpButton.getProperties().set ("onPicture", true); // so that it may be over something (--layout-check)
    addWarpButton.setTooltip ("Bend the wave out of shape. Each warp is a line of its own, with a knob and a socket. There can be up to four");
    addWarpButton.onClick = [this]
    {
        if (gallium::warpedits::add (osc, gallium::warpedits::suggest (osc)))
        {
            checkWiring();
            wavePreview.refresh();
        }
    };
    addAndMakeVisible (addWarpButton);
    addChildComponent (dropLine);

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
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 44, 15);
        slider.getProperties().set ("knobPadding", 3);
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
    setUp (spreadSlider, osc.spreadInput, "Spread", "Spread: how far out of tune the furthest copies are, in cents (hundredths of a semitone)");
    setUp (widthSlider, osc.widthInput, "Width", "Width: how far apart the copies are from left to right. At 0% they're all in the middle");
    setUp (blendCopiesSlider, osc.blendInput, "Blend", "Blend: how loud the copies are next to the one in the middle");
    setUp (phaseSpreadSlider, osc.phaseSpreadInput, "Phase", "Phase Spread: where the copies start. At 100% each starts somewhere of its own, new for every note. At 0% they start together, with a punch");
    setUp (tableSpreadSlider, osc.tableSpreadInput, "WT", "WT Spread: how far apart the copies are in the wavetable, so that each has a tone of its own");

    spacingToggle.setTooltip ("How far apart in pitch the copies are. Smooth: unevenly, so they shimmer without pulsing. Even: in equal steps, which pulses. "
                              "Close: most of them near the note. Random: new for every note");
    spacingToggle.setSelectedIndex ((int) osc.getSpacing());
    spacingToggle.onChange = [this] (int chosen) { osc.setSpacing ((gallium::Unison::Spacing) chosen); showCopies(); };
    addChildComponent (spacingToggle);
    stackBox.addItemList ({ "One pitch", "Octave up", "Octave + fifth", "2 octaves up", "Octave down" }, 1);
    stackBox.setTooltip ("Puts some of the copies in other octaves, or a fifth up");
    stackBox.setSelectedId ((int) osc.getStack() + 1, juce::dontSendNotification);
    stackBox.onChange = [this] { osc.setStack ((gallium::Unison::Stack) (stackBox.getSelectedId() - 1)); showCopies(); };
    addChildComponent (stackBox);

    followLiveTempoToggle.setButtonText ("Live tempo");
    followLiveTempoToggle.setToggleState (osc.getFollowLiveTempo(), juce::dontSendNotification);
    followLiveTempoToggle.onClick = [this]
    {
        osc.setFollowLiveTempo (followLiveTempoToggle.getToggleState());
        showWhatSetsIt();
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
        if (! isInHz())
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

    // Wired to a MIDI In, the note sets the frequency. Wiring changes from the canvas, so watch for it.
    playsMidi = isPlayingMidi();
    checkWiring();
    showWhatSetsIt();
    wiringWatch.startTimerHz (8);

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
    freqSlider.setMacroLinkingAllowed (isInHz());
    showWhatSetsIt();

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

void OscillatorNodeComponent::showWhatSetsIt()
{
    // A note sets the pitch. In BPM it only starts the cycle, unless Live tempo
    // has it look for a length near the note's own.
    freqSlider.setOverridden (isPlayingMidi() && (isInHz() || osc.getFollowLiveTempo()), "MIDI");
    detuneSlider.setOverridden (! isInHz());
    polyToggle.setTooltip (juce::String ("Play chords: each key gets its own voice. Off, it plays one note at a time")
                           + (isPlayingMidi() ? "" : ".\nWire a MIDI In to MIDI first"));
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
    return (isPlayingMidi() && osc.getPolyMode() && isInHz()) || osc.startPhaseInput.mode.load() != gallium::InputSourceMode::constant;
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
    if (const int warp = warpIndexOf (*in); warp >= 0)
        return warp < numWarpsShown;
    return in == &osc.startPhaseInput ? startPhaseShown : in == &osc.tablePositionInput ? positionShown : in == &osc.tableBlendInput ? blendShown : true;
}

bool OscillatorNodeComponent::canHaveUnison() const
{
    return isInHz(); // an LFO has no use for it
}

int OscillatorNodeComponent::unisonSocketsNeeded() const
{
    int needed = osc.getUnison() > 1 && canHaveUnison() ? (int) osc.shownSockets.load() : 0;
    const auto unison = unisonInputs();
    for (size_t i = 0; i < unison.size(); ++i)
        needed |= unison[i]->mode.load() == gallium::InputSourceMode::connection ? 1 << i : 0;
    return needed;
}

bool OscillatorNodeComponent::canShowSocket (int index) const
{
    const auto unison = unisonInputs();
    return unisonShown && std::find (unison.begin(), unison.end(), osc.inputs[(size_t) index].get()) != unison.end();
}

void OscillatorNodeComponent::showSocket (int index, bool shouldBeShown)
{
    const auto unison = unisonInputs();
    for (size_t i = 0; i < unison.size(); ++i)
        if (unison[i] == osc.inputs[(size_t) index].get())
        {
            const auto bit = (juce::uint32) 1 << i;
            osc.shownSockets = shouldBeShown ? osc.shownSockets.load() | bit : osc.shownSockets.load() & ~bit;
        }
    checkWiring();
}

int OscillatorNodeComponent::warpIndexOf (const gallium::InputPort& in) const
{
    const auto it = std::find (osc.warpInputs.begin(), osc.warpInputs.end(), &in);
    return it != osc.warpInputs.end() ? (int) (it - osc.warpInputs.begin()) : -1;
}

juce::String OscillatorNodeComponent::getInputName (int index) const
{
    // A warp's is in its menu.
    return warpIndexOf (*osc.inputs[(size_t) index]) >= 0 ? juce::String() : NodeComponent::getInputName (index);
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
    // The two that are only for cables, then those with a knob, then the warps, then any of Unison's.
    const auto* in = osc.inputs[(size_t) index].get();
    if (in->acceptsMidi)
        return 0;
    if (in == &osc.phaseInput)
        return 1;
    const auto unison = unisonInputs();
    return std::find (unison.begin(), unison.end(), in) != unison.end() ? 4 : warpIndexOf (*in) >= 0 ? 3 : 2;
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
    const bool position = table || isWired (osc.tablePositionInput), blend = table || isWired (osc.tableBlendInput);
    const bool unison = osc.getUnison() > 1 && canHaveUnison();
    const int unisonSockets = unisonSocketsNeeded();
    const auto warps = osc.getWarps();
    if (table)
        refreshTable();
    unisonToggle.setToggleState (osc.getUnison() > 1, juce::dontSendNotification);
    if (unison)
        copiesBox.showNumber();
    waveButtons.setSelectedIndex ((int) osc.getWaveform());
    if (now == playsMidi && startPhase == startPhaseShown && table == tableShown && position == positionShown && blend == blendShown
        && unison == unisonShown && unisonSockets == unisonSocketsShown && warps == warpsShown)
        return;
    if (std::exchange (warpsShown, warps) != warps)
        showWarps();
    startPhaseShown = startPhase;
    tableShown = table;
    positionShown = position;
    blendShown = blend;
    unisonShown = unison;
    unisonSocketsShown = unisonSockets;
    if (std::exchange (playsMidi, now) != now)
        showWhatSetsIt();
    updateSize();
}

// -- Warps -----------------------------------------------------------------------------

void OscillatorNodeComponent::showWarps()
{
    numWarpsShown = osc.getNumWarps();
    for (size_t i = 0; i < warpLines.size(); ++i)
    {
        auto& w = warpLines[i];
        const auto mode = warpsShown[i];
        const bool shown = mode != gallium::Warps::Mode::none;
        w.kind.setVisible (shown);
        w.grip.setVisible (shown);
        if (! shown)
            continue;
        const double neutral = (double) gallium::Warps::neutral (mode);
        w.kind.setSelectedId ((int) mode, juce::dontSendNotification);
        w.kind.setTooltip (whatWarpDoes (mode));
        w.slider.setTooltip (whatWarpDoes (mode));
        w.slider.setTitle (warpNames[(int) mode]);
        w.slider.getProperties().set ("fillFrom", neutral); // Bend goes both ways
        w.slider.setDoubleClickReturnValue (true, neutral);
        w.slider.setValue (osc.warpInputs[i]->constantValue.load(), juce::dontSendNotification);
        w.slider.repaint();
        w.grip.setTooltip (numWarpsShown > 1 ? "Drag up or down to put the warps in another order: each works on what the one above it made" : "");
        w.grip.setEnabled (numWarpsShown > 1);
    }
    addWarpButton.setVisible (numWarpsShown < gallium::Warps::most);
    addWarpButton.setButtonText (numWarpsShown == 0 ? "+ Warp" : "+"); // by then it's plain what it adds, and there's more to see behind it
}

void OscillatorNodeComponent::warpKindChosen (int index, int id)
{
    if (id == removeWarp)
    {
        gallium::warpedits::remove (osc, index);
        return tellCanvasLater();
    }
    if (id < 1 || id >= gallium::Warps::numModes)
        return;
    gallium::warpedits::change (osc, index, (gallium::Warps::Mode) id);
    checkWiring();
    wavePreview.refresh();
}

void OscillatorNodeComponent::dragWarp (int index, int y, bool isOver)
{
    // It goes where the mouse is: before the first line whose middle is below it.
    const auto lineOf = [this] (int warp)
    {
        for (int i = 0; i < (int) osc.inputs.size(); ++i)
            if (osc.inputs[(size_t) i].get() == osc.warpInputs[(size_t) warp])
                return getInputLine (i);
        return juce::Rectangle<int>();
    };
    int before = 0;
    while (before < numWarpsShown && y > lineOf (before).getCentreY())
        ++before;
    const int to = before > index ? before - 1 : before;

    dropLine.setVisible (! isOver && to != index);
    if (! isOver)
    {
        const int at = before < numWarpsShown ? lineOf (before).getY() : lineOf (numWarpsShown - 1).getBottom();
        dropLine.setBounds (8, at - 2, getWidth() - 16, 4);
        dropLine.toFront (false);
    }
    else if (to != index)
    {
        gallium::warpedits::move (osc, index, to);
        tellCanvasLater();
    }
}

void OscillatorNodeComponent::tellCanvasLater()
{
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<OscillatorNodeComponent> (this)]
    {
        if (safe != nullptr)
            if (auto* canvas = safe->findParentComponentOfClass<NodeGraphCanvas>())
                canvas->graphChangedByNode();
    });
}

OscillatorNodeComponent::WarpLine::Grip::Grip()
{
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

void OscillatorNodeComponent::WarpLine::Grip::paint (juce::Graphics& g)
{
    const auto& c = gallium::skin::get().colours;
    g.setColour ((isMouseOverOrDragging() && isEnabled() ? c.text : c.textDim).withMultipliedAlpha (isEnabled() ? 0.9f : 0.35f));
    const auto centre = getLocalBounds().toFloat().getCentre();
    for (const float x : { -2.0f, 2.0f })
        for (const float y : { -4.0f, 0.0f, 4.0f })
            g.fillEllipse (juce::Rectangle<float> (2.0f, 2.0f).withCentre (centre + juce::Point<float> (x, y)));
}

void OscillatorNodeComponent::DropLine::paint (juce::Graphics& g)
{
    g.setColour (gallium::skin::get().colours.accent);
    g.fillRoundedRectangle (getLocalBounds().toFloat().withSizeKeepingCentre ((float) getWidth(), 2.0f), 1.0f);
}

int OscillatorNodeComponent::getExtraContentHeight() const
{
    return (isInHz() ? 0 : 20 + 4)                                        // the lengths it goes through
         + 22 + 6                                                         // waveforms
         + (tableShown ? 22 + 6 + tableViewHeight : wavePreviewHeight) + 6 // the picture, with a wavetable's name
         + 20                                                             // Poly and Unison, or Full and Live tempo
         + (unisonShown ? 2 + unisonHeight + 2 : 0)
         + 6;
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

void OscillatorNodeComponent::paint (juce::Graphics& g)
{
    NodeComponent::paint (g);
    if (unisonArea.isEmpty() || isOverview())
        return;

    // What goes with Unison is together, on a patch of its own.
    const auto& s = gallium::skin::get();
    g.setColour (s.colours.text.withMultipliedAlpha (0.05f * getStrength()));
    g.fillRoundedRectangle (unisonArea.toFloat(), juce::jmin (s.shape.fieldCorner + 2.0f, 8.0f));
}

void OscillatorNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    const auto show = [] (bool shown, std::initializer_list<juce::Component*> parts)
    {
        for (auto* c : parts)
            c->setVisible (shown);
    };
    const bool hz = isInHz();

    show (! hz, { &syncStraightButton, &syncTripletButton, &syncDottedButton });
    if (! hz)
    {
        shareRow (area.removeFromTop (20).reduced (8, 0), { &syncStraightButton, &syncTripletButton, &syncDottedButton });
        area.removeFromTop (4);
    }

    waveButtons.setBounds (area.removeFromTop (22).reduced (8, 0));
    area.removeFromTop (6);

    show (tableShown, { &tableBox, &previousTable, &nextTable, &tableView });
    if (tableShown)
    {
        auto row = area.removeFromTop (22).reduced (8, 0);
        previousTable.setBounds (row.removeFromLeft (22));
        row.removeFromLeft (4);
        nextTable.setBounds (row.removeFromRight (22));
        row.removeFromRight (4);
        tableBox.setBounds (row);
        area.removeFromTop (6);
        tableView.setBounds (area.removeFromTop (tableViewHeight).reduced (8, 0));

        // The wave by itself is up between the names of the first two sockets and Out's.
        wavePreview.setBounds (juce::Rectangle<int>::leftTopRightBottom (88, getOutputLine (0).getY() + 2, getWidth() - 44, getOutputLine (0).getBottom() + rowHeight - 1));
    }
    else
        wavePreview.setBounds (area.removeFromTop (wavePreviewHeight).reduced (8, 0));
    area.removeFromTop (6);

    // Where there's the least of the picture behind it.
    const auto picture = (tableShown ? tableView.getBounds() : wavePreview.getBounds()).reduced (4);
    const int addWidth = numWarpsShown == 0 ? 46 : 18;
    addWarpButton.setBounds (juce::Rectangle<int> (addWidth, 16).withPosition (tableShown ? picture.getX() : picture.getRight() - addWidth, picture.getY()));
    for (int i = 0; i < numWarpsShown; ++i)
        for (int input = 0; input < (int) osc.inputs.size(); ++input)
            if (osc.inputs[(size_t) input].get() == osc.warpInputs[(size_t) i])
            {
                const auto place = getInputLine (input);
                auto& w = warpLines[(size_t) i];
                w.grip.setBounds (place.withX (14).withWidth (12));
                w.kind.setBounds (place.withX (28).withWidth (96).withSizeKeepingCentre (96, 20));
            }

    // A tick, and its number beside it.
    const auto tick = [] (juce::Rectangle<int> line, juce::ToggleButton& toggle, CountBox& count, int textWidth)
    {
        toggle.setBounds (line.removeFromLeft (textWidth));
        count.setBounds (line.removeFromLeft (CountBox::width).withSizeKeepingCentre (CountBox::width, CountBox::height));
    };
    auto line = area.removeFromTop (20);
    const auto right = line.withTrimmedLeft (secondTick);
    line = line.withTrimmedLeft (5);
    show (hz, { &polyToggle, &unisonToggle });
    show (! hz, { &fullToggle, &followLiveTempoToggle });
    voicesBox.setVisible (hz && isPlayingMidi() && osc.getPolyMode());
    if (hz)
    {
        polyToggle.setEnabled (isPlayingMidi());
        tick (line, polyToggle, voicesBox, 52);
        tick (right, unisonToggle, copiesBox, 68);
    }
    else
    {
        fullToggle.setBounds (line.withWidth (60));
        followLiveTempoToggle.setBounds (right);
    }

    show (unisonShown, { &copiesBox, &stackBox, &spacingToggle, &spreadSlider, &widthSlider, &blendCopiesSlider, &phaseSpreadSlider });
    tableSpreadSlider.setVisible (unisonShown && tableShown);
    unisonArea = {};
    if (unisonShown)
    {
        area.removeFromTop (2);
        unisonArea = area.removeFromTop (unisonHeight).reduced (8, 0);
        auto inside = unisonArea.reduced (4, 6);

        auto row = inside.removeFromTop (unisonKnobHeight);
        if (tableShown)
            shareRow (row, { &spreadSlider, &widthSlider, &blendCopiesSlider, &phaseSpreadSlider, &tableSpreadSlider }, 0);
        else
            shareRow (row, { &spreadSlider, &widthSlider, &blendCopiesSlider, &phaseSpreadSlider }, 0);
        inside.removeFromTop (3);
        spacingToggle.setBounds (inside.removeFromTop (20));
        inside.removeFromTop (5);
        stackBox.setBounds (inside.removeFromTop (20));
    }
}

} // namespace gallium::editor
