#include "SamplerNodeComponent.h"
#include "NodeGraphCanvas.h"
#include "Skin.h"
#include "ValueFormat.h"
#include "../Graph/Project.h"
#include "../Graph/Recordings.h"
#include "../Graph/SampleLibrary.h"
#include "../Graph/Sounds.h"

namespace gallium::editor
{

namespace
{
    struct Length { const char* name; double beats; };
    constexpr Length lengths[] = { { "1 beat", 1.0 }, { "2 beats", 2.0 }, { "1 bar", 4.0 }, { "2 bars", 8.0 }, { "4 bars", 16.0 }, { "8 bars", 32.0 } };

    /** Those of `paths` in `folder`, from the `i`th on, with a submenu for each folder in it. Path i is item firstId + i. */
    void addByFolder (juce::PopupMenu& menu, const juce::StringArray& paths, const juce::String& folder, int& i, int firstId, const juce::String& ticked)
    {
        while (i < paths.size() && paths[i].startsWith (folder))
        {
            const auto rest = paths[i].substring (folder.length());
            if (! rest.containsChar ('/'))
            {
                menu.addItem (firstId + i, rest, true, paths[i] == ticked);
                ++i;
                continue;
            }
            const auto name = rest.upToFirstOccurrenceOf ("/", false, false);
            juce::PopupMenu inside;
            addByFolder (inside, paths, folder + name + "/", i, firstId, ticked);
            menu.addSubMenu (name, inside);
        }
    }
}

SamplerNodeComponent::SamplerNodeComponent (gallium::SamplerNode& samplerNode, MacroLinkController& linkController, const NodeComponentContext& nodeContext)
    : NodeComponent (samplerNode), sampler (samplerNode), context (nodeContext),
      startSlider (sampler.startInput, linkController),
      endSlider (sampler.endInput, linkController),
      waveformDisplay (samplerNode, startSlider, endSlider),
      speedSlider (sampler.speedInput, linkController),
      volumeSlider (sampler.volumeInput, linkController)
{
    nodeWidth = 220; // for the waveform

    soundBox.setTextWhenNothingSelected ("Load a sound...");
    soundBox.onOpen = [this] { showLoadMenu(); };
    addAndMakeVisible (soundBox);
    refreshSoundBox();

    dragOutButton.getProperties().set ("skinRole", "toolbar");
    dragOutButton.getProperties().set ("icon", "dragOut");
    dragOutButton.setTooltip ("Drag this into your DAW, or a folder, as a WAV file. Or click to save it");
    dragOutButton.getName = [this]
    {
        const auto graphName = context.project != nullptr ? context.project->getDisplayName (context.path) : juce::String ("Recording");
        const bool hasNote = isRecordedAtNote() || isPlayingMidi() || sampler.rootNote.load() != gallium::SamplerNode::midiRootNote;
        return hasNote ? graphName + " " + noteName (sampler.rootNote.load()) : graphName;
    };
    dragOutButton.writeTo = [this] (const juce::File& file)
    {
        const auto sound = sampler.getCurrentSample();
        return sound != nullptr && gallium::recordings::writeWav (*sound, startSlider.getValue(), endSlider.getValue(), file);
    };
    addChildComponent (dragOutButton);

    addAndMakeVisible (waveformDisplay);

    addChildComponent (noteBox);

    for (int i = 0; i < (int) std::size (lengths); ++i)
        lengthBox.addItem (lengths[i].name, i + 1);
    lengthBox.getProperties().set ("fontSize", 12.0);
    lengthBox.setTooltip ("How long it's recorded for, at your DAW's tempo");
    lengthBox.onChange = [this]
    {
        if (const int i = lengthBox.getSelectedId() - 1; juce::isPositiveAndBelow (i, (int) std::size (lengths)))
            sampler.recordBeats = lengths[i].beats;
    };
    addChildComponent (lengthBox);

    takeButton.setTooltip ("Part of this is random: record it again until you like it");
    takeButton.onClick = [this] { ++sampler.recordTake; };
    addChildComponent (takeButton);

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

    startSlider.setRange (0.0, 1.0, 0.001);
    startSlider.textFromValueFunction = percentToText;
    startSlider.valueFromTextFunction = textToPercent;
    startSlider.setValue ((double) sampler.startInput.constantValue.load(), juce::dontSendNotification);
    startSlider.updateText(); // 0 was its value already, so setting it wrote nothing
    startSlider.onValueChange = [this] { sampler.startInput.constantValue = (float) startSlider.getValue(); };
    startSlider.setTooltip ("Where the sample starts, however it plays: looped, from MIDI, or with Play");
    addSetting (startSlider);

    endSlider.setRange (0.0, 1.0, 0.001);
    endSlider.textFromValueFunction = percentToText;
    endSlider.valueFromTextFunction = textToPercent;
    endSlider.setValue ((double) sampler.endInput.constantValue.load(), juce::dontSendNotification);
    endSlider.onValueChange = [this] { sampler.endInput.constantValue = (float) endSlider.getValue(); };
    endSlider.setTooltip ("Where the sample ends, however it plays: looped, from MIDI, or with Play");
    addSetting (endSlider);

    speedSlider.setRange ((double) gallium::SamplerNode::minSpeed, (double) gallium::SamplerNode::maxSpeed, 0.01);
    speedSlider.setValue ((double) sampler.speedInput.constantValue.load(), juce::dontSendNotification);
    speedSlider.onValueChange = [this] { sampler.speedInput.constantValue = (float) speedSlider.getValue(); };
    // Deliberately no setMacroLinkingAllowed()/setEnabled() dance here,
    // unlike OscillatorNodeComponent's own freqSlider -- Speed always
    // applies as a plain multiplier regardless of MIDI-follow, so this
    // slider never needs disabling; see SamplerNode.h's own header
    // comment and this class's own.
    addSetting (speedSlider);

    volumeSlider.setRange (0.0, 2.0, 0.01);
    volumeSlider.setValue ((double) sampler.volumeInput.constantValue.load(), juce::dontSendNotification);
    volumeSlider.onValueChange = [this] { sampler.volumeInput.constantValue = (float) volumeSlider.getValue(); };
    volumeSlider.setTooltip ("The sample's level: 1 plays it as recorded");
    addSetting (volumeSlider);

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
    recordingRow = sampler.isLinked();
    wiringWatch.startTimerHz (8);

    polyToggle.setButtonText ("Poly");
    polyToggle.setTooltip ("Play chords: each key gets its own copy of the sample. Off, it plays one note at a time.");
    polyToggle.setToggleState (sampler.polyMode.load(), juce::dontSendNotification);
    polyToggle.onClick = [this]
    {
        sampler.polyMode = polyToggle.getToggleState();
        resized(); // how many voices it plays shows while it's on
    };
    addChildComponent (polyToggle); // added, but hidden until Follow MIDI is on -- see layoutExtraContent()
    addChildComponent (voicesBox);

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
    checkRecording();
}

void SamplerNodeComponent::tell (const juce::String& title, const juce::String& message) const
{
    if (const auto* canvas = findParentComponentOfClass<NodeGraphCanvas>(); canvas != nullptr && canvas->onError != nullptr)
        canvas->onError (title, message);
}

juce::String SamplerNodeComponent::getMissingName() const
{
    if (! sampler.isMissing() || sampler.isLinked())
        return {};
    const auto file = gallium::sounds::Reference::fromString (sampler.getSoundName(), sampler.isSoundInPack()).getFileName();
    if (file.isNotEmpty())
        return file;
    const auto recording = gallium::sounds::Reference::fromString (sampler.getRecordingId(), false);
    return gallium::recordings::isId (recording.name) ? juce::String ("Recording") : recording.getFileName();
}

void SamplerNodeComponent::showLoadMenu()
{
    enum { find = 1, pick, openFolder, builtInFrom = 1000, yoursFrom = 100000 };
    const auto sounds = gallium::sounds::Kind::sound;
    const auto builtIn = gallium::samples::names(), yours = gallium::sounds::namesInFolder (sounds);
    const auto missing = getMissingName();

    juce::PopupMenu menu;
    if (missing.isNotEmpty())
    {
        menu.addItem (find, "Find " + missing + "...");
        menu.addSeparator();
    }
    menu.addItem (pick, "Audio file...");

    juce::PopupMenu inFolder;
    int i = 0;
    addByFolder (inFolder, yours, {}, i, yoursFrom, gallium::sounds::Reference::fromString (sampler.getSoundName(), false).name);
    if (yours.isEmpty())
        inFolder.addItem (-1, "The sounds in your saved patches go here", false);
    inFolder.addSeparator();
    inFolder.addItem (openFolder, "Open the folder");
    menu.addSubMenu ("Your sounds", inFolder);

    juce::PopupMenu builtInMenu;
    for (int n = 0; n < builtIn.size(); ++n)
        builtInMenu.addItem (builtInFrom + n, builtIn[n], true, builtIn[n] == sampler.getBuiltInName());
    menu.addSubMenu ("Built in", builtInMenu, ! builtIn.isEmpty());

    const juce::Component::SafePointer<SamplerNodeComponent> safeThis (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&soundBox), [safeThis, builtIn, yours, sounds] (int result)
    {
        if (safeThis == nullptr || result <= 0)
            return;
        const auto folder = gallium::sounds::folder (sounds);
        if (result == find || result == pick)
            safeThis->chooseFile();
        else if (result == openFolder)
        {
            folder.createDirectory();
            folder.startAsProcess();
        }
        else if (result >= yoursFrom)
            safeThis->load (folder.getChildFile (yours[result - yoursFrom]));
        else if (safeThis->sampler.loadBuiltIn (builtIn[result - builtInFrom]))
            safeThis->afterLoading();
    });
}

void SamplerNodeComponent::chooseFile()
{
    // Where the last one came from; to begin with, where the system likes to
    // start, or where a missing one used to be.
    static juce::File lastFolder;
    const auto missing = getMissingName();
    const auto was = sampler.getSoundName().upToLastOccurrenceOf ("|", false, false);
    const auto start = missing.isNotEmpty() && juce::File::isAbsolutePath (was) && juce::File (was).getParentDirectory().isDirectory() ? juce::File (was).getParentDirectory() : lastFolder;
    fileChooser = std::make_unique<juce::FileChooser> (
        missing.isNotEmpty() ? "Find " + missing : juce::String ("Load audio file..."), start, gallium::sounds::filePatterns());

    const int chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;

    // The node may be gone by the time the dialog closes.
    const juce::Component::SafePointer<SamplerNodeComponent> safeThis (this);

    fileChooser->launchAsync (chooserFlags, [safeThis] (const juce::FileChooser& fc)
    {
        if (safeThis == nullptr)
            return;

        const auto file = fc.getResult();
        if (file == juce::File())
            return; // dialog cancelled
        lastFolder = file.getParentDirectory();
        safeThis->load (file);
    });
}

void SamplerNodeComponent::load (const juce::File& file)
{
    const auto missing = getMissingName();
    // Message-thread decode -- see SamplerNode::loadFile()'s own comment on
    // why that's an accepted trade-off here rather than a background-thread
    // loader.
    if (! sampler.loadFile (file))
    {
        tell ("Couldn't load " + file.getFileName(), ! file.existsAsFile() ? "It isn't there any more."
                  : "This computer can't play it. If it's an audio file, convert it to WAV and load that.");
        return;
    }

    if (file.getSize() > gallium::sounds::maxKept)
        tell (file.getFileName() + " is a big file", "It's over " + juce::String (gallium::sounds::maxKept / (1024 * 1024))
                  + " MB, so your project plays it from where it is, instead of keeping a copy:\n\n" + file.getFullPathName()
                  + "\n\nDon't move or delete it while a project uses it. Saving the patch copies it to your Sounds folder.");
    if (missing.isNotEmpty())
        afterFinding (file); // last: it can make this component again
    else
        afterLoading();
}

void SamplerNodeComponent::afterFinding (const juce::File& file)
{
    refreshSoundBox();
    waveformDisplay.refreshSample();
    checkRecording();

    if (auto* canvas = findParentComponentOfClass<NodeGraphCanvas>())
        canvas->findMissingIn (file.getParentDirectory());
}

void SamplerNodeComponent::afterLoading()
{
    // Another sound has another root note: C3, until it's set. It isn't a
    // recording any more either, and nothing's wired in to record.
    sampler.rootNote = gallium::SamplerNode::midiRootNote;
    sampler.madeFrom = {};
    const bool wasLinked = sampler.isLinked();
    if (auto* canvas = findParentComponentOfClass<NodeGraphCanvas>(); canvas != nullptr && wasLinked)
        for (int i = 0; i < (int) sampler.inputs.size(); ++i)
            if (sampler.inputs[(size_t) i]->recorded)
                canvas->getGraph().disconnect (sampler.id, i);

    refreshSoundBox();
    waveformDisplay.refreshSample();
    checkRecording();

    if (auto* canvas = findParentComponentOfClass<NodeGraphCanvas>(); canvas != nullptr && wasLinked)
        canvas->graphChangedByNode(); // last: it makes this component again
}

bool SamplerNodeComponent::showsRecording() const
{
    return sampler.isLinked() || sampler.hasRecording();
}

bool SamplerNodeComponent::isRecordedAtNote() const
{
    return sampler.isLinked() && sampler.recordingHearsNotes;
}

void SamplerNodeComponent::checkRecording()
{
    const bool linked = sampler.isLinked();
    const auto state = juce::String ((int) linked) + juce::String ((int) showsRecording()) + juce::String ((int) sampler.recordingState)
                       + juce::String ((int) sampler.recordingIsRandom) + juce::String ((int) sampler.recordingHearsNotes)
                       + "/" + juce::String (sampler.rootNote.load()) + "/" + juce::String (sampler.recordBeats)
                       + "/" + sampler.getRecordingId() + "/" + sampler.getSoundName() + "/" + getMissingName();
    if (state == shownState)
        return;
    shownState = state;

    refreshSoundBox();
    noteBox.showNumber();
    noteBox.setTooltip (isRecordedAtNote() ? "The note it's recorded at. That key plays it back as it is; the others play it higher or lower. Click to type, or drag up and down"
                                           : "The key that plays it as it is; the others play it higher or lower. Set it to the note your sample is of, and every key is in tune. Click to type, or drag up and down");
    lengthBox.setVisible (linked);
    takeButton.setVisible (linked && sampler.recordingIsRandom);
    lengthBox.setSelectedId (0, juce::dontSendNotification);
    for (int i = 0; i < (int) std::size (lengths); ++i)
        if (juce::approximatelyEqual (lengths[i].beats, sampler.recordBeats))
            lengthBox.setSelectedId (i + 1, juce::dontSendNotification);
    if (lengthBox.getSelectedId() == 0)
        lengthBox.setText (valueformat::number (sampler.recordBeats, 2) + " beats", juce::dontSendNotification);

    recordingRow = linked;
    updateSize();
    repaint(); // the captions
}

int SamplerNodeComponent::getInputRow (int index) const
{
    const auto& in = *sampler.inputs[(size_t) index];
    return in.acceptsMidi ? 0 : in.recorded ? 1 : 2;
}

juce::String SamplerNodeComponent::getInputName (int index) const
{
    const auto& in = *sampler.inputs[(size_t) index];
    return in.recorded ? "Record " + in.name.substring (0, 1) : NodeComponent::getInputName (index);
}

juce::String SamplerNodeComponent::getTooltip()
{
    const auto mouse = getMouseXYRelative();
    for (int i = 0; i < (int) sampler.inputs.size(); ++i)
        if (sampler.inputs[(size_t) i]->recorded && getInputLine (i).withWidth (80).contains (mouse))
            return sampler.inputs[(size_t) i]->side.load() == gallium::InputPort::Side::right ? "The right side of the sound to record, if it has one of its own"
                                                                                               : "Wire a sound in here to record it, in place of a file";
    return {};
}

void SamplerNodeComponent::refreshSoundBox()
{
    using State = gallium::SamplerNode::RecordingState;
    const auto state = sampler.recordingState;
    const bool linked = sampler.isLinked();
    const auto missing = getMissingName();
    dragOutButton.setEnabled (sampler.hasRecording());
    dragOutButton.setVisible (showsRecording());

    const auto show = [this] (const juce::String& text, const juce::String& tooltip, bool isWrong = false)
    {
        if (isWrong)
            soundBox.getProperties().set ("boxColour", "danger");
        else
            soundBox.getProperties().remove ("boxColour");
        soundBox.setText (text, juce::dontSendNotification);
        soundBox.setTooltip (tooltip);
        soundBox.repaint();
    };

    if (linked)
    {
        if (state == State::goesRound)
            show ("Can't record itself", "What's wired into it is made from this same Sampler. Unplug one or the other", true);
        else if (state == State::failed)
            show ("Couldn't be recorded", {}, true);
        else if (state == State::hearsInput)
            show ("Recording, no audio in", "Audio In is silent in a recording: only what Gallium plays itself can be played again. Keep that catches everything");
        else
            show (state == State::making && ! sampler.hasRecording() ? "Recording..." : "Recording",
                  "Made from what's wired into it. Change anything behind it, and it's recorded again");
    }
    else if (sampler.hasRecording())
        show ("Recording", "Kept in your project. When you save the patch, it's a WAV file in your Sounds folder");
    else if (missing.isNotEmpty())
        show (missing + (sampler.isUnplayable() ? " can't play here" : " is missing"),
              sampler.isUnplayable() ? juce::String ("This computer can't play that kind of file. It's kept with your project all the same. To hear it here, convert it to WAV and load that")
                  : sampler.isSoundInPack() ? "It came with the pack \"" + sampler.getSoundName().upToFirstOccurrenceOf ("/", false, false) + "\", which isn't here. Add the pack, or click here to find it"
                  : "Gallium can't find it, so this Sampler is silent. Click here to show it where it is", true);
    else if (sampler.getBuiltInName().isNotEmpty())
        show (sampler.getBuiltInName(), "A sample built into Gallium. Click to load something else");
    else if (sampler.getSoundName().isEmpty())
        show ({}, "Load an audio file from your computer, one of your sounds, or a sample built into Gallium");
    else
    {
        const auto sound = gallium::sounds::Reference::fromString (sampler.getSoundName(), sampler.isSoundInPack());
        const auto file = gallium::sounds::fileOf (sound.id);
        show (sound.getFileName(), (file != juce::File() ? file.getFullPathName() : juce::String ("Kept in your project")) + ". Click to load something else");
    }
}

int SamplerNodeComponent::getExtraContentHeight() const
{
    int height = 22 + 6              // what it plays
                + waveformHeight + 6;

    if (recordingRow)
        height += 22 + 4 + (isRecordedAtNote() ? 22 : 0); // how long, and the note

    height += 20;                    // loop and play-on-load
    if (isPlayingMidi())
        height += 2 * 20;            // poly and retrigger, only while held and the root note

    return height + 4 + 22 + 8;      // play and stop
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
    auto row = area.removeFromTop (22).reduced (8, 0);
    if (showsRecording())
        dragOutButton.setBounds (row.removeFromRight (24));
    soundBox.setBounds (row);
    area.removeFromTop (6);

    waveformDisplay.setBounds (area.removeFromTop (waveformHeight).reduced (8, 0));
    area.removeFromTop (6);

    const bool midiMode = isPlayingMidi(), recordedAtNote = isRecordedAtNote();
    noteBox.setVisible (midiMode || recordedAtNote);
    if (recordingRow)
    {
        row = area.removeFromTop (22);
        nameLine (row, "Length");
        row.removeFromRight (8);
        takeButton.setBounds (row.removeFromRight (64).reduced (0, 1));
        row.removeFromRight (4);
        lengthBox.setBounds (row.removeFromRight (84).reduced (0, 1));
        if (recordedAtNote)
            nameLine (area.removeFromTop (22), "Note", noteBox, 44);
        area.removeFromTop (4);
    }

    // Ticks, in two columns.
    const auto twoTicks = [&area] (juce::Component& left, juce::Component& right)
    {
        const auto line = area.removeFromTop (20);
        left.setBounds (line.withX (5).withWidth (103));
        right.setBounds (line.withTrimmedLeft (108));
        return line;
    };
    twoTicks (loopToggle, playOnLoadToggle);

    for (auto* toggle : { &polyToggle, &onlyWhileHeldToggle, &retriggerToggle })
        toggle->setVisible (midiMode);
    voicesBox.setVisible (midiMode && sampler.polyMode.load());
    if (midiMode)
    {
        auto line = twoTicks (polyToggle, retriggerToggle);
        polyToggle.setBounds (line.withX (5).withWidth (50));
        voicesBox.setBounds (line.withX (57).withWidth (CountBox::width).withSizeKeepingCentre (CountBox::width, CountBox::height));

        line = area.removeFromTop (20);
        onlyWhileHeldToggle.setBounds (line.withX (5).withWidth (125));
        if (! recordedAtNote)
        {
            noteBox.setBounds (line.withX (getWidth() - 8 - 34).withWidth (34).withSizeKeepingCentre (34, CountBox::height));
            nameLine (line.withX (getWidth() - 8 - 34 - 30), "Root");
        }
    }

    area.removeFromTop (4);
    row = area.removeFromTop (22).reduced (8, 0);
    shareRow (row, { &playButton, &stopButton }, 6);
}

} // namespace gallium::editor
