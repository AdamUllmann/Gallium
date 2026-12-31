#pragma once

#include "NodeComponent.h"
#include "SegmentedModeToggle.h"
#include "MacroLinkableSlider.h"
#include "PortNumberBox.h"
#include "VoicesBox.h"
#include "WaveformEditor.h"
#include "WavetableBrowser.h"
#include "WavetableView.h"
#include "NodeComponentFactory.h"
#include "../Nodes/OscillatorNode.h"
#include "../Graph/TempoSync.h"

#include <array>
#include <vector>

namespace gallium::editor
{

/**
    Inline frequency/waveform/MIDI-follow controls, live on the Oscillator
    node itself -- plus the Hz/BPM frequency-mode toggle, a Poly checkbox
    shown only while MIDI-follow is on (see OscillatorNode.h's own comment
    on what that actually does), and, when BPM is selected, a "Live tempo"
    checkbox and the three independent tempo-sync family toggles ("4/4" /
    "Trip" / "Dot"). See OscillatorNode.h for what BPM mode actually does,
    and specifically what the "Live tempo" toggle changes about it.

    In BPM mode, freqSlider stops being a continuous Hz control and
    becomes a discrete step control instead: its range is an integer index
    into the current sorted step list (see TempoSync::collectLabeledSteps),
    and its text box shows the step's label ("1/4", "1/8 t", "1/4.") via
    Slider::textFromValueFunction rather than a raw number. A running
    Timer keeps that step list (BPM can change) and the slider's displayed
    position (the input might be modulated by a connection, not just this
    on-node constant) both live while BPM mode is active.

    freqSlider is a MacroLinkableSlider (see that class's own comment), but
    macro-linking is only ever *allowed* in Hz mode -- BPM mode repurposes
    the same slider to show a discrete step index rather than Hz directly,
    which a macro range captured from would be meaningless to
    OscillatorNode::process() (verified against its own source before this
    was designed: it always interprets a resolved Frequency value as Hz
    for its search-based snapping, regardless of what produced it).
    applyFrequencyModeToSlider() sets that allowed/disallowed state on
    every call, including at construction (safe -- it never touches an
    existing attachment, just whether a *new* one can start). Actually
    detaching an existing one only ever happens from freqModeToggle's own
    onChange, which -- unlike applyFrequencyModeToSlider() -- only ever
    fires from a genuine user click, never during setup: forcing a detach
    from inside applyFrequencyModeToSlider() itself would silently destroy
    a valid macro attachment loaded from a saved patch the instant this
    component's constructor ran, before the user ever touched anything.
*/
class OscillatorNodeComponent : public NodeComponent,
                                 private juce::Timer
{
public:
    OscillatorNodeComponent (gallium::OscillatorNode& oscillatorNode, MacroLinkController& linkController, const NodeComponentContext& nodeContext);
    ~OscillatorNodeComponent() override;

    // The sockets there's no use for just now are left out.
    int getVisibleInputCount() const override;
    bool isInputShown (int index) const override;
    bool isInputConnectable (int index) const override { return isInputShown (index); }

protected:
    int getInputRow (int index) const override;
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;
    void paint (juce::Graphics& g) override;

private:
    void timerCallback() override;

    void applyFrequencyModeToSlider();
    void applySliderValueToNode();

    // deriveAnchorFromConstantValue: true when (re-)entering BPM mode --
    // derive a fresh anchor from whatever Hz value is currently in the
    // input. false when just reacting to a sync family toggle change
    // while already in BPM mode -- re-snap the *existing* anchor to
    // whichever available step is now nearest it, rather than re-deriving
    // from the input (which the direct anchored computation, see
    // OscillatorNode.h, doesn't keep updated once an anchor is set).
    void rebuildSteps (bool deriveAnchorFromConstantValue);

    gallium::OscillatorNode& osc;
    const NodeComponentContext context;

    SegmentedModeToggle freqModeToggle { "Hz", "BPM" };
    MacroLinkableSlider freqSlider;

    // Only shown/laid out in Hz mode -- see OscillatorNode.h's own comment
    // on detuneInput for why it has no effect at all in BPM mode.
    MacroLinkableSlider detuneSlider;
    juce::ComboBox waveBox;

    // The waveform's picture, in the empty space beside the input sockets;
    // click it for the waveform editor.
    WavePreview wavePreview;
    PortNumberBox volumeBox; // beside its Volume socket
    void openWaveEditor();

    // Whether its MIDI socket is wired (so the note sets the frequency),
    // checked a few times a second since that changes on the canvas.
    bool isPlayingMidi() const;
    void checkWiring();
    bool playsMidi = false;

    // Whether the Start Phase socket is there: only with its slider, or
    // while something is still plugged into it. WT Position's is while it
    // plays a wavetable, and WT Blend's only with something plugged into it.
    bool needsStartPhase() const;
    bool startPhaseShown = false, tableShown = false, positionShown = false, blendShown = false;

    // Its wavetable: what it's called, which opens the browser; the ones
    // before and after it; its picture; and the way through it.
    struct TableBox : juce::ComboBox
    {
        std::function<void()> onOpen;
        void showPopup() override;
    };
    TableBox tableBox;
    juce::SharedResourcePointer<WavetableCards> tableCards; // so that they're only read once
    juce::TextButton previousTable, nextTable;
    WavetableView tableView;
    MacroLinkableSlider positionSlider, blendSlider;
    static constexpr int tableViewHeight = 104;
    juce::String shownTable; // the name in the box
    void refreshTable();
    void openTableBrowser();
    void chooseTableFile (const juce::String& title);
    void saveTable();
    void pointBoxAt (std::unique_ptr<juce::Component> content);
    std::weak_ptr<gallium::Node> getSharedNode() const;
    std::unique_ptr<juce::FileChooser> fileChooser;
    juce::Component::SafePointer<class WavetableBrowser> browser; // while they're open
    juce::Component::SafePointer<WaveEditorPanel> editor;
    juce::TimedCallback wiringWatch { [this] { checkWiring(); } };

    // Only shown/laid out while it plays MIDI -- see
    // OscillatorNode.h's own comment on Poly mode for exactly what it
    // does and the one other setting (Hz, not BPM, frequency mode) it
    // also needs to actually take effect.
    juce::ToggleButton polyToggle;
    VoicesBox voicesBox { [this] { return osc.getPolyVoices(); }, [this] (int count) { osc.setPolyVoices (count); } }; // while it's on

    // Only shown/laid out while polyToggle is actually checked -- unlike
    // detuneSlider's Hz-mode gating (which merely excludes one mode
    // where it's inert), startPhaseInput has no effect at all unless Poly
    // specifically is on, so it's fair to be stricter here than
    // polyToggle's own visibility condition is about itself -- see
    // OscillatorNode.h's own comment on startPhaseInput.
    MacroLinkableSlider startPhaseSlider;

    // Every note as several copies of itself: see Unison in OscillatorNode.h. All
    // but the tick only show while it's on: how many and in which octaves, a row of
    // knobs, and how they're spaced. Their sockets show only with something plugged
    // in, like WT Blend's.
    juce::ToggleButton unisonToggle, fullToggle; // either, beside the waveform: one for a sound, one for an LFO
    VoicesBox copiesBox { [this] { return osc.getUnison(); }, [this] (int count) { osc.setUnison (count); unisonCopies = osc.getUnison(); showCopies(); }, "copy", "copies", 2 };
    MacroLinkableSlider spreadSlider, widthSlider, blendCopiesSlider, phaseSpreadSlider, tableSpreadSlider;
    juce::ComboBox stackBox;
    SegmentedModeToggle spacingToggle { "Smooth", "Even", "Close", "Random" };
    juce::Rectangle<int> unisonArea, spacingCaption;
    static constexpr int unisonKnobHeight = 58;
    int unisonCopies = 7; // how many the tick turns on
    bool unisonShown = false;
    bool canHaveUnison() const;
    void showCopies(); // in the pictures, as they're changed
    int unisonSocketsShown = 0; // a bit for each
    int wiredUnisonSockets() const;
    std::array<const gallium::InputPort*, 5> unisonInputs() const { return { &osc.spreadInput, &osc.widthInput, &osc.blendInput, &osc.tableSpreadInput, &osc.phaseSpreadInput }; }

    // Only shown/laid out when freqModeToggle selects BPM.
    juce::ToggleButton followLiveTempoToggle;
    juce::TextButton syncStraightButton { "4/4" };
    juce::TextButton syncTripletButton { "Trip" };
    juce::TextButton syncDottedButton { "Dot" };

    // The current sorted, labeled step list freqSlider walks through in
    // BPM mode -- rebuilt whenever BPM, or which sync families are
    // enabled, changes. Empty in Hz mode (unused there).
    std::vector<gallium::TempoSync::Step> currentSteps;
    double typedLength = 0.0; // a length just typed into the box, until the slider has taken it in
};

} // namespace gallium::editor
