#pragma once

#include "NodeComponent.h"
#include "NodeComponentFactory.h"
#include "MacroLinkController.h"
#include "../Nodes/SubgraphNode.h"

#include <memory>
#include <vector>

namespace gallium::editor
{

/**
    One macro of a subgraph, as a knob on its Subgraph node -- bound to
    that node's matching input socket, coloured like the macro inside.

      - Turning it sets the socket's constant (what the inner macro is set
        to) -- the same value the macro's own knob shows when you're
        inside the subgraph.
      - Wire a signal into its port dot instead and it follows that signal
        (per sample -- see Macro::signal); MIDI works the same way via the
        text format.
      - Arm a macro of the *parent* graph ("Link" in the toolbar) and drag
        the knob to put it under that macro, sweeping the full 0..1 range;
        right-click to unassign.
    While driven by anything but its own constant, the knob shows the live
    value and can't be turned.
*/
class MacroPortKnob : public juce::Slider,
                      private juce::Timer
{
public:
    MacroPortKnob (gallium::SubgraphNode& node, int inputIndex, MacroLinkController& linkController);
    ~MacroPortKnob() override;

    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void paint (juce::Graphics& g) override;

    /** The inner macro's colour, or a neutral one if it's gone. */
    juce::Colour getMacroColour() const;

private:
    void timerCallback() override;
    gallium::InputPort& port() const { return *node.inputs[(size_t) inputIndex]; }

    gallium::SubgraphNode& node;
    const int inputIndex;
    MacroLinkController& linkController;

    bool awaitingArmDrag = false;
    juce::Point<float> armStart;

    // EXPERIMENT: per-socket modulation depth (see ModulationUi.h). While
    // a cable moves this knob, a ring in the cable's colour runs from the
    // knob's position to where the cable's full swing takes it, with a dot
    // at its end to drag (up/down), or Alt-drag anywhere on the knob.
    float angleFor (float proportion) const;
    juce::Point<float> depthHandlePosition() const;
    float ringRadius() const;
    bool draggingDepth = false;
    float depthDragStartY = 0.0f, depthDragStartDepth = 0.0f, lastShownModulated = 0.0f;
};

/**
    The Subgraph node on the canvas. Title = the graph's name; a status
    line says whether it's linked to a saved graph (and how many nodes
    share it), a modified copy, or a new graph not saved yet; "Open" steps
    into it. Graph Input sockets are ordinary port rows; the subgraph's
    macros are stacked below as MacroPortKnobs, each with its own port dot
    on the left edge so it can be wired like any other input.
*/
class SubgraphNodeComponent : public NodeComponent,
                              private juce::Timer
{
public:
    SubgraphNodeComponent (gallium::SubgraphNode& node, MacroLinkController& linkController, const NodeComponentContext& context);
    ~SubgraphNodeComponent() override;

    juce::Point<float> getInputPortCenter (int index) const override;
    int getVisibleInputCount() const override { return subgraph.getNumSignalInputs(); }
    int getConnectableInputCount() const override { return (int) subgraph.inputs.size(); }

    void paint (juce::Graphics& g) override;

protected:
    juce::String getTitleText() const override;
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    void timerCallback() override;
    juce::String getStatusText() const;
    juce::Rectangle<float> macroDotBounds (int macroRow) const;
    juce::Rectangle<int> macroRowBounds (int macroRow) const;

    gallium::SubgraphNode& subgraph;
    NodeComponentContext context;

    juce::TextButton openButton { "Open" };

    // EXPERIMENT: play the whole subgraph once per note.
    juce::ToggleButton perNoteToggle { "Once per note" };
    juce::ComboBox voicesBox;
    static constexpr int perNoteRowHeight = 28;
    std::vector<std::unique_ptr<MacroPortKnob>> knobs;

    int extraTop = 0; // y where layoutExtraContent()'s area starts -- macro rows hang off it
    juce::String lastTitle, lastStatus;

    static constexpr int statusRowHeight = 18;
    static constexpr int openRowHeight = 24;
    static constexpr int macroRowHeight = 48;
};

} // namespace gallium::editor
