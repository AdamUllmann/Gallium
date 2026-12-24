#include "SamplerNodeComponent.h"
#include "ValueFormat.h"
#include "../Graph/SampleLibrary.h"

namespace gallium::editor
{

SamplerNodeComponent::SamplerNodeComponent (gallium::SamplerNode& samplerNode, MacroLinkController& linkController)
    : NodeComponent (samplerNode), sampler (samplerNode),
      startSlider (sampler.startInput, linkController),
      endSlider (sampler.endInput, linkController),
      waveformDisplay (samplerNode, startSlider, endSlider),
      speedSlider (sampler.speedInput, linkController),
      volumeSlider (sampler.volumeInput, linkController)
{
    // Wider than the 190px default -- the waveform display and the
    // side-by-side Start/End sliders both want more breathing room than
    // this node's earlier, simpler control set did.
    nodeWidth = 220;

    loadButton.setTooltip ("Load an audio file from your computer, or one of the samples built into Gallium");
    loadButton.onClick = [this]
    {
        const auto builtIn = gallium::samples::names();
        if (builtIn.isEmpty())
        {
            chooseFile();
            return;
        }

        juce::PopupMenu menu;
        menu.addItem (1, "Audio file...");
        menu.addSectionHeader ("Built in");
        for (int i = 0; i < builtIn.size(); ++i)
            menu.addItem (100 + i, builtIn[i], true, builtIn[i] == sampler.getBuiltInName());

        const juce::Component::SafePointer<SamplerNodeComponent> safeThis (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loadButton),
                            [safeThis, builtIn] (int result)
        {
            if (safeThis == nullptr || result == 0)
                return;
            if (result == 1)
            {
                safeThis->chooseFile();
                return;
            }
            safeThis->sampler.loadBuiltIn (builtIn[result - 100]);
            safeThis->refreshFileLabel();
            safeThis->waveformDisplay.refreshSample();
        });
    };
    addAndMakeVisible (loadButton);

    fileLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    fileLabel.getProperties().set ("skinColour", "textSecondary");
    fileLabel.setJustificationType (juce::Justification::centredLeft);
    fileLabel.setMinimumHorizontalScale (0.6f); // shrink rather than truncate-with-no-indication when a filename is long
    addAndMakeVisible (fileLabel);
    refreshFileLabel();

    addAndMakeVisible (waveformDisplay);

    // Fractional 0..1 across the whole file -- see SamplerNode.h's own
    // comment on startInput/endInput for why. Percentage display via
    // textFromValueFunction/valueFromTextFunction rather than changing
    // the slider's own range to [0,100], so the underlying value stays
    // identical to what's actually stored on the InputPort -- the same
    // reasoning OscillatorNodeComponent's own BPM-mode step display
    // already established for a slider whose displayed number isn't
    // directly its own stored value.
    const auto percentToText = [] (double v) { return valueformat::number (v * 100.0, v > 0.0 && v < 1.0 ? 1 : 0) + "%"; };
    const auto textToPercent = [] (const juce::String& text) { return text.getDoubleValue() / 100.0; };

    startSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    startSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 44, 20);
    setSliderCaption (startSlider, "Start");
    startSlider.setRange (0.0, 1.0, 0.001);
    startSlider.textFromValueFunction = percentToText;
    startSlider.valueFromTextFunction = textToPercent;
    startSlider.setValue ((double) sampler.startInput.constantValue.load(), juce::dontSendNotification);
    startSlider.updateText(); // 0 was its value already, so setting it wrote nothing
    startSlider.onValueChange = [this] { sampler.startInput.constantValue = (float) startSlider.getValue(); };
    startSlider.setTooltip ("Where the sample starts, however it plays: looped, from MIDI, or with Play");
    addAndMakeVisible (startSlider);

    endSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    endSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 44, 20);
    setSliderCaption (endSlider, "End");
    endSlider.setRange (0.0, 1.0, 0.001);
    endSlider.textFromValueFunction = percentToText;
    endSlider.valueFromTextFunction = textToPercent;
    endSlider.setValue ((double) sampler.endInput.constantValue.load(), juce::dontSendNotification);
    endSlider.onValueChange = [this] { sampler.endInput.constantValue = (float) endSlider.getValue(); };
    endSlider.setTooltip ("Where the sample ends, however it plays: looped, from MIDI, or with Play");
    addAndMakeVisible (endSlider);

    speedSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    speedSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 52, 20);
    setSliderCaption (speedSlider, "Speed");
    speedSlider.setRange ((double) gallium::SamplerNode::minSpeed, (double) gallium::SamplerNode::maxSpeed, 0.01);
    speedSlider.setValue ((double) sampler.speedInput.constantValue.load(), juce::dontSendNotification);
    speedSlider.onValueChange = [this] { sampler.speedInput.constantValue = (float) speedSlider.getValue(); };
    // Deliberately no setMacroLinkingAllowed()/setEnabled() dance here,
    // unlike OscillatorNodeComponent's own freqSlider -- Speed always
    // applies as a plain multiplier regardless of MIDI-follow, so this
    // slider never needs disabling; see SamplerNode.h's own header
    // comment and this class's own.
    addAndMakeVisible (speedSlider);

    volumeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    volumeSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 52, 20);
    setSliderCaption (volumeSlider, "Volume");
    volumeSlider.setRange (0.0, 2.0, 0.01);
    volumeSlider.setValue ((double) sampler.volumeInput.constantValue.load(), juce::dontSendNotification);
    volumeSlider.onValueChange = [this] { sampler.volumeInput.constantValue = (float) volumeSlider.getValue(); };
    volumeSlider.setTooltip ("The sample's level: 1 plays it as recorded");
    addAndMakeVisible (volumeSlider);

    loopToggle.setButtonText ("Loop");
    loopToggle.setToggleState (sampler.loop.load(), juce::dontSendNotification);
    loopToggle.onClick = [this] { sampler.loop = loopToggle.getToggleState(); };
    addAndMakeVisible (loopToggle);

    playOnLoadToggle.setButtonText ("Play on load");
    playOnLoadToggle.setTooltip ("Start playing by itself when the patch is opened, as if you'd pressed Play");
    playOnLoadToggle.setToggleState (sampler.playOnLoad.load(), juce::dontSendNotification);
    playOnLoadToggle.onClick = [this] { sampler.playOnLoad = playOnLoadToggle.getToggleState(); };
    addAndMakeVisible (playOnLoadToggle);

    // The note options show while its MIDI socket is wired; that changes
    // on the canvas, so watch for it.
    playsMidi = isPlayingMidi();
    wiringWatch.startTimerHz (8);

    polyToggle.setButtonText ("Poly");
    polyToggle.setTooltip ("Play chords: each key gets its own copy of the sample. Off, it plays one note at a time.");
    polyToggle.setToggleState (sampler.polyMode.load(), juce::dontSendNotification);
    polyToggle.onClick = [this] { sampler.polyMode = polyToggle.getToggleState(); };
    addChildComponent (polyToggle); // added, but hidden until Follow MIDI is on -- see layoutExtraContent()

    onlyWhileHeldToggle.setButtonText ("Only while held");
    onlyWhileHeldToggle.setTooltip ("Sound only while a MIDI note is currently held. Off lets a triggered sample keep playing (or looping) through note release.");
    onlyWhileHeldToggle.setToggleState (sampler.playOnlyWhileMidiHeld.load(), juce::dontSendNotification);
    onlyWhileHeldToggle.onClick = [this] { sampler.playOnlyWhileMidiHeld = onlyWhileHeldToggle.getToggleState(); };
    addChildComponent (onlyWhileHeldToggle);

    retriggerToggle.setButtonText ("Retrigger");
    retriggerToggle.setTooltip ("Every new MIDI note restarts the sample from the beginning, rather than only changing pitch while it keeps playing.");
    retriggerToggle.setToggleState (sampler.retriggerOnMidi.load(), juce::dontSendNotification);
    retriggerToggle.onClick = [this] { sampler.retriggerOnMidi = retriggerToggle.getToggleState(); };
    addChildComponent (retriggerToggle);

    playButton.setTooltip ("Play the sample once from its start, without MIDI");
    playButton.onClick = [this] { sampler.triggerManualPlay(); };
    addAndMakeVisible (playButton);

    stopButton.setTooltip ("Stop everything currently playing on this node.");
    stopButton.onClick = [this] { sampler.triggerManualStop(); };
    addAndMakeVisible (stopButton);

    updateSize();

    // Covers the case this component is constructed for a node that
    // already has a sample loaded (a saved patch being restored, or
    // this component being rebuilt after some unrelated graph change)
    // -- resized() (triggered by updateSize() just above) already calls
    // rebuildSummary() itself, but this makes the intent explicit rather
    // than relying on that as a side effect, and guarantees the
    // waveform is correct even if this component somehow gets its
    // bounds set before its very first layout pass runs.
    waveformDisplay.refreshSample();
}

void SamplerNodeComponent::chooseFile()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        "Load audio file...", juce::File(),
        "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.wma");

    const int flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;

    // The node may be gone by the time the dialog closes.
    const juce::Component::SafePointer<SamplerNodeComponent> safeThis (this);

    fileChooser->launchAsync (flags, [safeThis] (const juce::FileChooser& fc)
    {
        if (safeThis == nullptr)
            return;

        const auto file = fc.getResult();
        if (file == juce::File())
            return; // dialog cancelled

        // Message-thread decode -- see SamplerNode::loadFile()'s
        // own comment on why that's an accepted trade-off here
        // rather than a background-thread loader.
        safeThis->sampler.loadFile (file);
        safeThis->refreshFileLabel();
        safeThis->waveformDisplay.refreshSample();
    });
}

void SamplerNodeComponent::refreshFileLabel()
{
    const auto& file = sampler.getFile();

    if (sampler.getBuiltInName().isNotEmpty())
    {
        fileLabel.setText (sampler.getBuiltInName(), juce::dontSendNotification);
        fileLabel.setTooltip ("A sample built into Gallium");
    }
    else if (file == juce::File())
    {
        fileLabel.setText ("No file loaded", juce::dontSendNotification);
        fileLabel.setTooltip ({});
    }
    else
    {
        fileLabel.setText (file.getFileName(), juce::dontSendNotification);
        fileLabel.setTooltip (file.getFullPathName());
    }
}

int SamplerNodeComponent::getExtraContentHeight() const
{
    int height = 8 + 22 + 6   // load button + file label row
                + 56 + 6      // waveform display
                + sliderRowHeight + 6 // start/end crop slider row
                + sliderRowHeight + 6 // speed slider
                + sliderRowHeight + 6 // volume slider
                + 20 + 6;     // loop and play-on-load toggles

    if (isPlayingMidi())
        height += (20 + 6) * 3; // poly, only-while-held, retrigger toggles

    height += 22 + 6; // manual play/stop row

    return height;
}

bool SamplerNodeComponent::isPlayingMidi() const
{
    return sampler.midiInput.mode.load() == gallium::InputSourceMode::connection
        || sampler.followMidiPitch.load(); // a patch from before MIDI sockets
}

void SamplerNodeComponent::checkWiring()
{
    const bool now = isPlayingMidi();
    if (now == playsMidi)
        return;
    playsMidi = now;
    updateSize(); // the note options show only while it plays MIDI
}

void SamplerNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);

    auto loadRow = area.removeFromTop (22);
    loadButton.setBounds (loadRow.removeFromLeft (60));
    loadRow.removeFromLeft (4);
    fileLabel.setBounds (loadRow);
    area.removeFromTop (6);

    waveformDisplay.setBounds (area.removeFromTop (56));
    area.removeFromTop (6);

    auto cropRow = area.removeFromTop (sliderRowHeight);
    startSlider.setBounds (cropRow.removeFromLeft (cropRow.getWidth() / 2 - 3));
    cropRow.removeFromLeft (6);
    endSlider.setBounds (cropRow);
    area.removeFromTop (6);

    speedSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);

    volumeSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);

    auto loopRow = area.removeFromTop (20);
    loopToggle.setBounds (loopRow.removeFromLeft (70));
    playOnLoadToggle.setBounds (loopRow);

    const bool midiMode = isPlayingMidi();
    polyToggle.setVisible (midiMode);
    onlyWhileHeldToggle.setVisible (midiMode);
    retriggerToggle.setVisible (midiMode);

    if (midiMode)
    {
        area.removeFromTop (6);
        polyToggle.setBounds (area.removeFromTop (20));
        area.removeFromTop (6);
        onlyWhileHeldToggle.setBounds (area.removeFromTop (20));
        area.removeFromTop (6);
        retriggerToggle.setBounds (area.removeFromTop (20));
    }

    area.removeFromTop (6);
    auto transportRow = area.removeFromTop (22);
    playButton.setBounds (transportRow.removeFromLeft (transportRow.getWidth() / 2 - 3));
    transportRow.removeFromLeft (6);
    stopButton.setBounds (transportRow);
}

} // namespace gallium::editor
