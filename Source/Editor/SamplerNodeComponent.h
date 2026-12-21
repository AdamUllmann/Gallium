#pragma once

#include "NodeComponent.h"
#include "MacroLinkableSlider.h"
#include "SampleWaveformDisplay.h"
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
*/
class SamplerNodeComponent : public NodeComponent
{
public:
    SamplerNodeComponent (gallium::SamplerNode& samplerNode, MacroLinkController& linkController);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    void chooseFile();
    void refreshFileLabel();

    gallium::SamplerNode& sampler;

    juce::TextButton loadButton { "Load..." };
    juce::Label fileLabel;

    // Declared before waveformDisplay -- it holds references to these
    // two, constructed in member-declaration order, so they have to
    // exist first.
    MacroLinkableSlider startSlider;
    MacroLinkableSlider endSlider;

    SampleWaveformDisplay waveformDisplay;

    MacroLinkableSlider speedSlider;
    MacroLinkableSlider volumeSlider;

    juce::ToggleButton loopToggle;
    juce::ToggleButton playOnLoadToggle;
    // Whether its MIDI socket is wired (so the note options apply),
    // checked a few times a second since that changes on the canvas.
    bool isPlayingMidi() const;
    void checkWiring();
    bool playsMidi = false;
    juce::TimedCallback wiringWatch { [this] { checkWiring(); } };

    // Only shown/laid out while it plays MIDI -- see
    // SamplerNode.h's own comments on what each actually does.
    juce::ToggleButton polyToggle;
    juce::ToggleButton onlyWhileHeldToggle;
    juce::ToggleButton retriggerToggle;

    juce::TextButton playButton { "Play" };
    juce::TextButton stopButton { "Stop" };

    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerNodeComponent)
};

} // namespace gallium::editor
