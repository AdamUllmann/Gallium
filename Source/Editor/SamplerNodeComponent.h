#pragma once

#include "NodeComponent.h"
#include "NodeComponentFactory.h"
#include "MacroLinkableSlider.h"
#include "SampleWaveformDisplay.h"
#include "DragOutButton.h"
#include "NoteBox.h"
#include "VoicesBox.h"
#include "../Nodes/SamplerNode.h"

#include <memory>

namespace gallium::editor
{

/**
    Inline file-load, waveform/crop display, Speed, Loop, MIDI-follow/
    Poly/gate/retrigger, and manual Play/Stop controls, live on the
    Sampler node itself -- see OscillatorNodeComponent for the general
    pattern this follows (a checkbox that reveals a further row or two
    of controls only while it's on) and Nodes/SamplerNode.h for what
    each of those controls actually does.

    Simpler than OscillatorNodeComponent in one respect: speedSlider
    never needs disabling or a mode dance the way freqSlider does when
    Oscillator's own MIDI-follow is on. Speed always applies as an
    always-on multiplier here -- MIDI pitch-tracking, when on, multiplies
    it rather than replacing it (see SamplerNode.h's own header comment)
    -- so it stays a plain, permanently macro-linkable continuous slider
    regardless of any other checkbox's state.

    **startSlider/endSlider are ordinary linear MacroLinkableSliders, not
    the rotary style "knob" might suggest** -- MacroLinkableSlider's own
    range-handle-drag (how a macro attachment's own [min, max] gets set)
    is hard-coded to horizontal x-coordinate math throughout, the same
    as every other MacroLinkableSlider in this codebase; a rotary style
    would silently break that gesture rather than just looking
    different, so this deliberately matches speedSlider's own style
    rather than the word "knob" literally.

    fileChooser is a member (rather than a local inside the Load button's
    onClick) because juce::FileChooser has to stay alive for the
    duration of its own async dialog; the callback itself is guarded by
    a SafePointer, the same pattern MacroToolbar::showColourPicker()
    already uses for its own async popup, since this component (and the
    node it's attached to) could be deleted while the OS file dialog is
    still open.

    While it records what's wired into it (see "Recordings" in SamplerNode.h),
    at two sockets on the waveform's left edge, there's a row of its own under
    the waveform: the note it's made at (if keys play it), its length, and
    another take if there's anything random in it.

    The note box is also there whenever MIDI plays the Sampler, whatever it
    plays: the key that plays that as it is, among the other MIDI options.
    With neither, no key makes a difference, so there's no box.
*/
class SamplerNodeComponent : public NodeComponent,
                             public juce::TooltipClient
{
public:
    SamplerNodeComponent (gallium::SamplerNode& samplerNode, MacroLinkController& linkController, const NodeComponentContext& nodeContext);

    // Its last two inputs are drawn on the waveform.
    int getVisibleInputCount() const override { return (int) sampler.inputs.size() - 2; }
    int getConnectableInputCount() const override { return (int) sampler.inputs.size(); }
    juce::Point<float> getInputPortCenter (int index) const override;
    void paint (juce::Graphics& g) override;

    /** The two sockets on the waveform have no names beside them: hovering says what they're for. */
    juce::String getTooltip() override;

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    void showLoadMenu();
    void chooseFile();
    void load (const juce::File& file);
    void refreshFileLabel();
    void afterLoading(); // a file or a built-in sample, in place of whatever was there

    /** The name of the file it should play but can't find, or empty. */
    juce::String getMissingName() const;
    /** `file` is what was missing. Others in this graph that are missing too are often beside it. */
    void afterFinding (const juce::File& file);
    void tell (const juce::String& title, const juce::String& message) const;

    /** Whether it plays a recording, or will when it's made. */
    bool showsRecording() const;
    void checkRecording();
    bool isRecordedAtNote() const; // so the note box is beside the length

    gallium::SamplerNode& sampler;
    const NodeComponentContext context;

    juce::TextButton loadButton { "Load..." };
    juce::Label fileLabel;
    DragOutButton dragOutButton;

    // Declared before waveformDisplay -- it holds references to these
    // two, constructed in member-declaration order, so they have to
    // exist first.
    MacroLinkableSlider startSlider;
    MacroLinkableSlider endSlider;

    SampleWaveformDisplay waveformDisplay;

    NoteBox noteBox { sampler.rootNote };
    juce::Label rootLabel; // beside it among the MIDI options; over it in the recording's row

    // Only while it records.
    juce::ComboBox lengthBox;
    juce::TextButton takeButton { "New take" };
    bool recordingRow = false;
    juce::String shownState; // what the label and the row were last made for

    MacroLinkableSlider speedSlider;
    MacroLinkableSlider volumeSlider;

    juce::ToggleButton loopToggle;
    juce::ToggleButton playOnLoadToggle;
    // Whether its MIDI socket is wired (so the note options apply),
    // checked a few times a second since that changes on the canvas.
    bool isPlayingMidi() const;
    void checkWiring();
    bool playsMidi = false;
    juce::TimedCallback wiringWatch { [this] { checkWiring(); checkRecording(); } };

    // Only shown/laid out while it plays MIDI -- see
    // SamplerNode.h's own comments on what each actually does.
    juce::ToggleButton polyToggle;
    VoicesBox voicesBox { [this] { return sampler.getPolyVoices(); }, [this] (int count) { sampler.setPolyVoices (count); } }; // while it's on
    juce::ToggleButton onlyWhileHeldToggle;
    juce::ToggleButton retriggerToggle;

    juce::TextButton playButton { "Play" };
    juce::TextButton stopButton { "Stop" };

    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerNodeComponent)
};

} // namespace gallium::editor
