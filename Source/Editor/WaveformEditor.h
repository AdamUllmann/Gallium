#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "UnisonPicture.h"
#include "WarpPicture.h"
#include "CloseButton.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/WaveHarmonics.h"

#include <functional>
#include <memory>
#include <vector>

namespace gallium::editor
{

/**
    The picture of an Oscillator's waveform, on the node. Of a wavetable,
    that's the wave that's playing, moving as WT Position does: smaller then,
    in the empty space beside the sockets, since the whole table has the big
    one (WavetableView). Unison's other copies are behind it, faintly (UnisonPicture).
    Click it to change that one in the waveform editor
    (WaveEditorPanel).
*/
class WavePreview : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit WavePreview (gallium::OscillatorNode& node);
    ~WavePreview() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { pressed = true; }
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { setLit (true); }
    void mouseExit (const juce::MouseEvent&) override { setLit (false); }

    std::function<void()> onClick;

    /** Shows what the Oscillator has now, without waiting for the next look at it. */
    void refresh() { timerCallback(); }

    /** The custom shape, or the built-in waveform's. */
    static gallium::CustomWave::Shape shapeFor (const gallium::OscillatorNode& node);

    /** The same as it's drawn: from where it goes up through the middle, as waves
        usually are. A saw and a triangle play from another point in their cycle. */
    static gallium::CustomWave::Shape drawnFromTheMiddle (const gallium::OscillatorNode& node);

private:
    void timerCallback() override;
    void setLit (bool shouldBeLit);
    static int startsAt (const gallium::OscillatorNode& node); // how many of CustomWave::numPoints into the cycle that is
    static std::vector<float> oneCycle (const gallium::OscillatorNode& node); // from its start, finely enough to warp

    gallium::OscillatorNode& osc;
    int shownWaveform = -1;
    int shownVersion = -1;
    std::shared_ptr<const gallium::Wavetable> table; // while it plays one
    float at = 0.0f;                                 // and where in it
    UnisonPicture unison;                            // drawn behind it
    WarpPicture warps;                               // what it's drawn through
    bool tellsOfGhosts = false;                      // in the tooltip
    bool lit = false; // under the mouse
    bool pressed = false; // here: a press that only closed the editor lets go here too
};

/**
    The waveform editor: one wave, seen and edited two ways --
      - **Draw**: drag across the big display to draw it;
      - **Harmonics**: additive, like Serum's harmonic editor -- drag
        across the bars to set each harmonic's level (top) and phase
        (bottom); right-drag clears.
    Buttons start it from a basic shape, and Smooth softens a drawing.

    Along the bottom are the waves of the Oscillator's wavetable: a click
    chooses the one to change, and plays it. A drawn waveform has just the
    one, and adding another makes a wavetable of it.

    Every change plays at once. A waveform's shape is part of the patch. A
    wavetable is a file (Graph/Sounds.h), so a changed one is another,
    "Growl edited": what it was made from stays as it is.

    It edits the Oscillator through a weak pointer, so closing it, or
    deleting the node while it's open, is always safe.
*/
class WaveEditorPanel : public juce::Component, private juce::Timer
{
public:
    WaveEditorPanel (std::weak_ptr<gallium::Node> oscillator, std::function<void()> onChanged);
    ~WaveEditorPanel() override;

    /** Asks where to save the wavetable, and does. Not done here: on some systems this box closes when the dialog opens. */
    std::function<void()> onSave;

    /** Says something at the bottom, in place of the hint. */
    void tell (const juce::String& message);

    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class DrawView;
    class HarmonicsView;
    class Strip;

    struct State
    {
        std::vector<float> waves; // one after another, length() samples each
        int selected = 0;         // the one on show
        bool isTable = false;     // a wavetable's, not a drawn waveform
        bool isAsOpened = false;  // nothing's been changed
        gallium::WaveHarmonics harmonics; // of the one on show
        bool isDrawn = false;             // it's been drawn on since, so they're to be worked out again
    };
    State now;
    std::vector<State> undone, done; // for undo and redo

    int length() const noexcept { return now.isTable ? gallium::Wavetable::waveSize : gallium::CustomWave::numPoints; }
    int count() const noexcept { return (int) (now.waves.size() / (size_t) length()); }
    float* wave() noexcept { return now.waves.data() + (size_t) now.selected * (size_t) length(); }

    gallium::OscillatorNode* getOscillator() const;

    // A change: begin() first, so it can be undone, then changed() as often as
    // it takes, which plays it, and finish(), which keeps it.
    void begin();
    void drawn();
    void harmonicsChanged();
    void changed();
    void finish();
    void play();
    void step (std::vector<State>& from, std::vector<State>& to);

    void findHarmonics();
    void startFrom (int waveform);
    void smooth();

    void select (int index);
    void add();
    void remove();
    void move (int from, int gap);
    void goToSelected(); // WT Position, so that it's heard
    void showWaves();    // after there are more, fewer or others

    void showView (bool harmonicsView);
    void showHint();
    void timerCallback() override;

    std::weak_ptr<gallium::Node> oscillator;
    std::function<void()> onChanged;
    struct
    {
        gallium::OscillatorNode::Waveform waveform = gallium::OscillatorNode::Waveform::sine;
        juce::String table;
        bool isInPack = false;
        juce::var written;
    } opened; // what the Oscillator had then
    bool toPlay = false, toKeep = false;
    juce::uint32 playNext = 0;
    float shownAt = -1.0f; // where WT Position is, among the waves

    juce::TextButton drawTab { "Draw" }, harmonicsTab { "Harmonics" };
    juce::Label startLabel { {}, "Start from" };
    juce::TextButton sineButton { "Sine" }, sawButton { "Saw" }, squareButton { "Square" }, triangleButton { "Triangle" };
    juce::TextButton smoothButton { "Smooth" };
    CloseButton closeButton;
    juce::TextButton addButton { "Add" }, deleteButton { "Delete" }, saveButton { "Save as..." };
    juce::Label hint;
    std::unique_ptr<DrawView> drawView;
    std::unique_ptr<HarmonicsView> harmonicsView;
    juce::Viewport stripViewport;
    std::unique_ptr<Strip> strip;
};

} // namespace gallium::editor
