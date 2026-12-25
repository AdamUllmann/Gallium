#pragma once

#include "HoverReveal.h"
#include <JuceHeader.h>
#include "MacroLinkController.h"
#include "../Graph/NodeGraph.h"
#include "../MacroParameterPool.h"

#include <functional>
#include <memory>
#include <vector>

namespace gallium::editor
{

class MacroToolbar;

/**
    One macro's own on-screen widget: an editable name, a rotary knob
    coloured to match the macro, a Link toggle, and a small colour-swatch
    button -- plus a delete ("x") button in the corner. Lives entirely
    inside MacroToolbar, which owns and lays out a row of these; all the
    actual graph-mutating logic (delete, colour-pick, arm/disarm linking,
    and now routing a value change through this macro's own host
    parameter slot) is delegated straight back to `owner` rather than
    duplicated here.

    A private juce::Timer, same pattern (and same 20Hz rate)
    Editor/MacroLinkableSlider already uses for its own live tracking:
    while hostSlot >= 0, this macro's own value can now change for a
    reason other than dragging valueSlider right here -- host automation
    playback, or the host's own generic UI for this parameter -- so the
    knob needs to poll macro.value (already kept current by
    MacroParameterPool::syncFromHost(), once per audio block) and reflect
    it, unless the user is actively dragging valueSlider right now, the
    same "don't fight the user's own drag" guard MacroLinkableSlider's
    own timerCallback() already uses.
*/
class MacroWidget : public juce::Component,
                     private juce::Timer
{
public:
    MacroWidget (gallium::Macro& macroToShow, MacroToolbar& ownerToolbar);
    ~MacroWidget() override;

    /** Keeps this widget's own Link button in sync with MacroLinkController's actual armed state -- see MacroToolbar's own subscription to it. */
    void setLinkActive (bool active);

    /** Re-reads name/colour/value from the underlying Macro -- e.g. after a colour picked from the palette menu. */
    void refreshFromMacro();

    /** Whether scrolling over the knob turns it. If not, it scrolls the bar. */
    void setWheelTurnsKnob (bool turns) { valueSlider.setScrollWheelEnabled (turns); }

    void resized() override;
    void paint (juce::Graphics& g) override;
    /** The macro's value (as a percentage) in the middle of its knob. */
    void paintOverChildren (juce::Graphics& g) override;

    gallium::Macro& macro;

private:
    void timerCallback() override;

    /** Repaints the percentage beside the knob if the number has changed. */
    void updateValueText();

    MacroToolbar& owner;

    juce::Label nameLabel;
    juce::TextButton deleteButton { "x" };
    juce::Slider valueSlider;
    juce::TextButton linkButton { "Link" };
    juce::TextButton colourButton;
    HoverReveal deleteReveal { *this, deleteButton }; // x only on hover
    juce::Rectangle<int> valueArea; // where the percentage is drawn
    int shownPercent = -1;          // the percentage last drawn there
};

/**
    The "at the top of the graph" macro control strip: one MacroWidget per
    Macro currently in the graph, plus a "+" button to add another.

    Not a node -- see Graph/Macro.h for why a macro deliberately lives
    outside the node graph's own topology. This toolbar is the only place
    that creates, deletes, renames, or recolours a Macro; a parameter
    actually gets attached to one over on the canvas, by dragging its own
    slider while a macro armed here is waiting -- see
    Editor/MacroLinkableSlider for the actual mechanism, and
    MacroLinkController for the small piece of shared state that connects
    the two ("Link" here arms it; a slider claiming it disarms it, the
    same way clicking Link a second time would).
*/
class MacroToolbar : public juce::Component
{
public:
    /**
        macroParameterPoolToUse is the host-automation pool for the root
        graph's macros -- or nullptr for a subgraph's toolbar, whose macros
        never own a host slot: they're driven by the Subgraph node's own
        knobs in the parent graph instead (see Nodes/SubgraphNode.h), so a
        knob turned here is routed through onSetValue to that node's
        matching input rather than written to the macro directly.
    */
    MacroToolbar (gallium::NodeGraph& graphToDisplay, MacroLinkController& linkController, gallium::MacroParameterPool* macroParameterPoolToUse);
    ~MacroToolbar() override;

    /** Rebuilds every widget from the graph's current macro list -- call after a wholesale graph replacement (e.g. GraphEditorPanel after a text-mode save). */
    void refreshFromGraph();

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

    /** How tall the strip wants to be: a full row of knobs, or a slim bar with just "Add macro" while there are none. */
    int getPreferredHeight() const noexcept { return widgets.empty() ? emptyHeight : fullHeight; }

    /** Fired when getPreferredHeight() changes (the first macro added, the last removed) -- the owner lays out again. */
    std::function<void()> onPreferredHeightChanged;

    /** Fired after anything here changes a macro's colour, or after a macro is added/removed -- the canvas needs to repaint (port dot colours, and every MacroLinkableSlider's own overlay) whenever this fires. */
    std::function<void()> onMacrosChanged;

    /** Subgraph toolbars only (no host pool): where a knob turned here actually goes -- see the constructor. Unset: written to the macro directly. */
    std::function<void (gallium::Macro&, float)> onSetValue;

    /** Fired when a widget's delete ("x") button is clicked, before anything is actually removed -- GraphEditorPanel shows its own ConfirmationOverlay and calls deleteMacroConfirmed() only if the user confirms. */
    std::function<void (const juce::String& macroId, const juce::String& macroName)> onRequestDeleteConfirmation;

    /** Adds a macro, or returns nullptr if there's no room for one. */
    gallium::Macro* addMacro();

    /** Actually removes the macro (via NodeGraph::removeMacro(), which also reverts every port it was attached to) -- called by GraphEditorPanel once the user has confirmed. */
    void deleteMacroConfirmed (const juce::String& macroId);

    /** Routes a macro's own UI-driven value change (its rotary knob)
        through the host parameter that owns its slot, via
        MacroParameterPool::setValueFromUI() -- so a host actually sees
        and can record the change -- falling back to a direct write only
        for the (rare) case this macro has no slot at all, same as every
        macro's value always worked before this feature existed. Called by
        MacroWidget, and for the board's knobs that are on a macro, rather
        than writing macro.value directly. */
    void setMacroValue (gallium::Macro& macro, float newValue);

private:
    friend class MacroWidget;
    void requestLink (gallium::Macro& macro, bool active);
    void requestDelete (gallium::Macro& macro);
    void showColourPicker (gallium::Macro& macro, MacroWidget& widget);

    void rebuildWidgets();

    gallium::NodeGraph& graph;
    MacroLinkController& linkController;
    gallium::MacroParameterPool* macroParameterPool; // nullptr for a subgraph's toolbar

    bool isFull() const;

    // More knobs than fit scroll sideways: with the mouse wheel, or the thin
    // scroll bar under them.
    juce::Viewport viewport;
    juce::Component strip;
    std::vector<std::unique_ptr<MacroWidget>> widgets;
    juce::TextButton addButton { "+" };

    static constexpr int widgetWidth = 88; // square: the bar's 100px height less its 6px margins
    static constexpr int fullHeight = 100, emptyHeight = 40;
    int laidOutHeight = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MacroToolbar)
};

} // namespace gallium::editor
