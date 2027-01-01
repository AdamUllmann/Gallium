#pragma once

#include "NodeComponent.h"
#include "SegmentedModeToggle.h"
#include "MacroLinkableSlider.h"
#include "ChooserBox.h"
#include "CountBox.h"
#include "UnitBox.h"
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
    The Oscillator's controls: its settings beside their sockets, a button for
    each waveform, the wave's picture, and Poly and Unison. Frequency is in Hz or
    BPM, which is only the unit it's given in. In BPM there's also a "Live
    tempo" checkbox and the three independent tempo-sync family toggles ("4/4" /
    "Trip" / "Dot"). See OscillatorNode.h for what BPM mode actually does,
    and specifically what the "Live tempo" toggle changes about it.

    Its sockets stay where they are whatever's switched on: what comes and goes is
    below what doesn't. While MIDI sets the pitch, Frequency is still there, greyed
    out, and says so.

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
    detaching an existing one only ever happens from frequencyUnit's own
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
    bool canShowSocket (int index) const override;
    void showSocket (int index, bool shouldBeShown) override;

protected:
    int getInputRow (int index) const override;
    juce::String getInputName (int index) const override;
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;
    void paint (juce::Graphics& g) override;

private:
    void timerCallback() override;

    void applyFrequencyModeToSlider();
    void showWhatSetsIt(); // greys out what does nothing now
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

    UnitBox frequencyUnit { { { "Hz", "Hz", "times a second" }, { "BPM", "BPM", "note lengths" } } };
    MacroLinkableSlider freqSlider;
    MacroLinkableSlider detuneSlider; // no effect in BPM -- see OscillatorNode.h's own comment on detuneInput -- so greyed out there
    MacroLinkableSlider volumeSlider;

    SegmentedModeToggle waveButtons { "Sine", "Saw", "Square", "Triangle", "Custom: draw your own", "Wavetable" };

    // The waveform's picture; click it for the waveform editor. With a
    // wavetable, the big one is the whole table's, and this is beside the
    // sockets, so it's always there.
    WavePreview wavePreview;
    static constexpr int wavePreviewHeight = 54;
    void openWaveEditor();

    // Whether its MIDI socket is wired (so the note sets the frequency),
    // checked a few times a second since that changes on the canvas.
    bool isPlayingMidi() const;
    bool isInHz() const { return osc.getFrequencyMode() == gallium::OscillatorNode::FrequencyMode::hz; }
    void checkWiring();
    bool playsMidi = false;

    // Whether Start Phase is there: only while it does something, or while
    // something is still plugged into it. WT Position and WT Blend are while
    // it plays a wavetable, or the same.
    bool needsStartPhase() const;
    bool startPhaseShown = false, tableShown = false, positionShown = false, blendShown = false;

    // Its wavetable: what it's called, which opens the browser; the ones
    // before and after it; its picture; and the way through it.
    ChooserBox tableBox;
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

    // Its warps (OscillatorNode::setWarps()), a line for each, like any other setting's but
    // that what kind it is is a menu, which also takes it out again, and that the dots before
    // that drag it up or down. The button that adds one is in a corner of the wave's picture,
    // so an Oscillator without any is no bigger for it.
    struct WarpLine
    {
        WarpLine (gallium::InputPort& input, MacroLinkController& linkController) : slider (input, linkController) {}

        struct Grip : public juce::Component, public juce::SettableTooltipClient
        {
            Grip();
            void paint (juce::Graphics& g) override;
            void mouseEnter (const juce::MouseEvent&) override { repaint(); }
            void mouseExit (const juce::MouseEvent&) override { repaint(); }
            void mouseDrag (const juce::MouseEvent& e) override { if (onDrag) onDrag (e.getEventRelativeTo (getParentComponent()).y, false); }
            void mouseUp (const juce::MouseEvent& e) override { repaint(); if (onDrag && ! e.mouseWasClicked()) onDrag (e.getEventRelativeTo (getParentComponent()).y, true); }

            std::function<void (int y, bool isOver)> onDrag;
        };
        Grip grip;
        juce::ComboBox kind;
        MacroLinkableSlider slider;
    };
    std::array<WarpLine, (size_t) gallium::Warps::most> warpLines;
    juce::TextButton addWarpButton { "+ Warp" };
    gallium::OscillatorNode::WarpModes warpsShown {};
    int numWarpsShown = 0;
    void showWarps();                            // what kinds they are
    void warpKindChosen (int index, int id);
    void dragWarp (int index, int y, bool isOver);
    void tellCanvasLater();                      // that cables may have moved. It makes this component again
    int warpIndexOf (const gallium::InputPort& in) const;

    /** Where a warp being dragged would go. */
    struct DropLine : public juce::Component
    {
        DropLine() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override;
    };
    DropLine dropLine;

    // Greyed out until something plays it: see OscillatorNode.h's own
    // comment on Poly mode for exactly what it does. Not there in BPM,
    // where it does nothing.
    juce::ToggleButton polyToggle;
    CountBox voicesBox { [this] { return osc.getPolyVoices(); }, [this] (int count) { osc.setPolyVoices (count); }, 1, gallium::OscillatorNode::maxPolyVoices }; // while it's on
    MacroLinkableSlider startPhaseSlider;

    // Every note as several copies of itself: see Unison in OscillatorNode.h. All
    // but the tick and how many only show while it's on: a row of knobs, how
    // they're spaced and in which octaves. Their sockets show only with something
    // plugged in, or once they're asked for (showSocket()), below the others.
    juce::ToggleButton unisonToggle, fullToggle; // either: one for a sound, one for an LFO
    CountBox copiesBox { [this] { return osc.getUnison(); }, [this] (int count) { osc.setUnison (count); unisonCopies = osc.getUnison(); showCopies(); }, 2, gallium::Unison::maxCopies };
    MacroLinkableSlider spreadSlider, widthSlider, blendCopiesSlider, phaseSpreadSlider, tableSpreadSlider;
    juce::ComboBox stackBox;
    SegmentedModeToggle spacingToggle { "Smooth", "Even", "Close", "Random" };
    juce::Rectangle<int> unisonArea;
    static constexpr int unisonKnobHeight = 56, unisonHeight = 6 + unisonKnobHeight + 3 + 20 + 5 + 20 + 6;
    int unisonCopies = 7; // how many the tick turns on
    bool unisonShown = false;
    bool canHaveUnison() const;
    void showCopies(); // in the pictures, as they're changed
    int unisonSocketsShown = 0; // a bit for each
    int unisonSocketsNeeded() const;
    std::array<const gallium::InputPort*, 5> unisonInputs() const { return { &osc.spreadInput, &osc.widthInput, &osc.blendInput, &osc.tableSpreadInput, &osc.phaseSpreadInput }; }

    // Only shown/laid out in BPM.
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
