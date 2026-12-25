#pragma once

#include <JuceHeader.h>
#include "../Graph/Project.h"

#include <functional>
#include <memory>
#include <vector>

namespace gallium::editor
{

/**
    The Board view: the effect chain before the main graph's Audio Out
    (Graph/EffectChain.h), drawn as a row of pedals.

        [Source] -- (+) -- [Drive] -- (+) -- [Reverb] -- [+ Add effect] -- [Audio Out]

    It's only a view. Nothing about the board is stored: every time the
    graph changes it reads the chain again, and everything done here is
    an ordinary edit of the graph (one undo step each, and the Graph view
    shows it too). Whatever comes before the first pedal -- the synth,
    Audio In, a whole patch -- is the one Source block; clicking it goes
    to the Graph view.

    Each pedal is a Subgraph node:
      - its knobs are the subgraph's macros, the same knobs its node has
        in the graph. A knob driven by a cable or a macro shows that and
        can't be turned here. Right-click one to add it to the macro bar,
        where it can be automated from your DAW;
      - the footswitch is the node's Bypass;
      - drag its name to move it along the chain; the arrow opens it in
        the Graph view; the cross takes it out of the chain and the graph.

    The board doesn't edit the graph itself: it asks its owner (the
    GraphEditorPanel) through the callbacks below, which does the edit and
    then calls refresh().
*/
class PedalboardView : public juce::Component,
                       private juce::Timer
{
public:
    explicit PedalboardView (gallium::Project& projectToShow);
    ~PedalboardView() override;

    /** Reads the chain again and rebuilds the pedals. */
    void refresh();

    /** Scrolls the pedal at `chainIndex` into view (-1: the last one). */
    void reveal (int chainIndex);

    /** A + was clicked: add an effect so it ends up at `chainIndex` in the chain. */
    std::function<void (int chainIndex)> onAddEffect;

    /** Open this pedal's graph in the Graph view. */
    std::function<void (const juce::String& nodeId)> onOpen;

    /** Take this pedal out of the chain and delete it. */
    std::function<void (const juce::String& nodeId)> onRemove;

    /** Move this pedal so it's at `newIndex` in the chain. */
    std::function<void (const juce::String& nodeId, int newIndex)> onMove;

    /** Make a main-graph macro that drives this pedal's knob (its input socket `inputIndex`). */
    std::function<void (const juce::String& nodeId, int inputIndex)> onPinKnob;

    /** A knob that's on a macro was turned: set the macro to this (0 to 1). */
    std::function<void (gallium::Macro& macro, float value)> onTurnMacro;

    /** A knob was turned or a footswitch pressed: nothing is rewired, but the project changed. */
    std::function<void()> onValueChanged;

    /** The Source block was clicked. */
    std::function<void()> onShowGraph;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void visibilityChanged() override;

private:
    class Pedal;
    class Block;
    class AddSlot;
    class Strip;

    void timerCallback() override;

    /** Everything about the chain the board draws, as text: when it changes, the board is rebuilt. */
    juce::String describeChain() const;

    void later (std::function<void (PedalboardView&)> fn);
    void layoutStrip();
    void pedalDragged (Pedal& pedal, int stripX);
    void pedalDropped (Pedal& pedal);
    int dropIndexFor (const Pedal& pedal) const;

    gallium::Project& project;
    juce::String lastDescription;

    juce::Viewport viewport;
    std::unique_ptr<Strip> strip;
    std::unique_ptr<Block> source, output;
    std::vector<std::unique_ptr<Pedal>> pedals;
    std::vector<std::unique_ptr<AddSlot>> slots; // one before each pedal, then the big one at the end
    int dropIndicatorX = -1;                     // while a pedal is dragged: where it would go, in strip coordinates

    juce::Label hintLabel;

    static constexpr int pedalWidth = 176;
    static constexpr int blockWidth = 132;
    static constexpr int slotWidth = 40;
    static constexpr int margin = 28;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalboardView)
};

} // namespace gallium::editor
