#pragma once

#include "HoverReveal.h"
#include "MacroLinks.h"
#include <JuceHeader.h>
#include "../Graph/Node.h"
#include "GalliumLookAndFeel.h"

namespace gallium::editor
{

class MacroLinkableSlider;

/** Height of a node's slider row: a 22px slider plus the caption above it (see setSliderCaption). */
inline constexpr int sliderRowHeight = 22 + sliderCaptionHeight;

/**
    The visual representation of a single Node on the graph canvas: a
    rounded box with a title bar (a delete button at its own top-right,
    mirroring the name at top-left), a row per input/output port, and
    (optionally, via subclassing) inline controls for that node's own
    parameters -- see OscillatorNodeComponent for the pattern.

    Lives entirely in "world" coordinates -- it never knows pan/zoom exists.
    That's handled once, up at NodeGraphEditor, via a transform applied to
    the whole canvas this component is a child of (JUCE cascades that
    transform to children automatically, for both drawing and for
    un-transforming incoming mouse coordinates).

    Selection and dragging both go through Listener (NodeGraphCanvas, in
    practice) rather than being handled locally: dragging always moves
    *every currently selected node* together, not just this one, so the
    actual position bookkeeping has to live somewhere that can see the
    whole selection, not on any single node's own component. A plain
    click on a node not already selected replaces the selection with just
    that node first (see mouseDown()); a ctrl/cmd-click toggles this node
    in the selection without touching any other selected node. Either way,
    Node::editorPosition is what NodeGraphCanvas actually writes to as a
    drag proceeds, same as before this existed -- layout still persists
    across editor open/close exactly the same way.

    Port dots double as connection handles: mouseDown/mouseDrag/mouseUp
    starting on a port notify Listener instead of starting a drag or a
    selection change, so the canvas can draw a live cable and complete a
    connection on release.
*/
class NodeComponent : public juce::Component
{
public:
    struct Listener
    {
        virtual ~Listener() = default;

        /** canvasPos is already converted into the parent canvas's local ("world") coordinates. */
        virtual void portDragStarted (NodeComponent& source, bool fromOutput, int portIndex, juce::Point<float> canvasPos) = 0;
        virtual void portDragged (juce::Point<float> canvasPos) = 0;
        virtual void portDragEnded (juce::Point<float> canvasPos) = 0;

        // -- Selection and group dragging -- see NodeGraphCanvas, the only
        // real implementation of this interface, for the actual selection
        // state these all read/write.
        virtual bool isNodeSelected (NodeComponent& source) const = 0;
        virtual void selectOnlyNode (NodeComponent& source) = 0;
        virtual void toggleNodeSelected (NodeComponent& source) = 0;
        virtual void groupDragStarted() = 0;
        virtual void groupDragged (juce::Point<float> canvasDelta) = 0;

        /** The node's own delete button (top-right of its title bar) was clicked. */
        virtual void deleteNodeRequested (NodeComponent& source) = 0;

        /** A right-click on the node, away from its sockets and controls. */
        virtual void nodeMenuRequested (NodeComponent& source) = 0;

        /** A right-click on an output, or its name. */
        virtual void outputMenuRequested (NodeComponent& source, int outputIndex) = 0;

        /** An empty MIDI socket was clicked (not dragged): offer to connect it to a MIDI In. */
        virtual void midiSocketClicked (NodeComponent& source, int inputPortIndex) = 0;
    };

    explicit NodeComponent (gallium::Node& nodeToDisplay);
    ~NodeComponent() override = default;

    void setListener (Listener* newListener) noexcept { listener = newListener; }

    /** Double-clicking a slider puts it back to what a new node of this type
        has. For those that don't already have somewhere to go back to. */
    void setUpDoubleClicks();

    /** Lets this node's inputs be put under a macro: by a click on the socket or its name while a Link button is lit, or a right-click. */
    void setMacroLinkController (MacroLinkController& controller) noexcept { canvasLinks = &controller; }
    gallium::Node& getNode() noexcept { return node; }

    /** Purely a visual flag -- NodeGraphCanvas is what actually decides who's selected and calls this on every affected component afterward. Draws a highlighted border when true. */
    void setSelected (bool shouldBeSelected);

    /** Zoomed far out (NodeGraphCanvas::setViewZoom): the node draws as a
        block in its category's colour with its name large enough to read at
        `zoom`, and its controls are hidden and can't be clicked. Its ports
        stay where they are, so cables still meet them. */
    void setOverview (bool shouldBeOverview, float zoom);
    void lookAndFeelChanged() override { overviewTitle.clear(); }

    /** True if `c` is part of a node drawn as a block in the overview, so
        it isn't drawn: an animated display can skip its work and its
        repaints, which would otherwise redraw that part of the canvas for
        nothing. setOverview (false) repaints the node, so nothing is stale. */
    static bool isHiddenInOverview (const juce::Component& c);
    bool isSelected() const noexcept { return selected; }

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

    // Forwarded up to the canvas/viewport so the mouse wheel still zooms the
    // whole graph even when the cursor happens to be over a node -- JUCE
    // doesn't bubble wheel events to parent components on its own.
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

    /** Port centre, in this component's own local coordinates. Virtual so a node that draws some of its own inputs somewhere other than the standard port rows (Subgraph's macro knobs) can say where. */
    virtual juce::Point<float> getInputPortCenter (int index) const;
    juce::Point<float> getOutputPortCenter (int index) const;

    /**
        How many inputs (from the front) can be dragged from/dropped onto --
        normally the same as getVisibleInputCount(), but a node that draws
        some inputs in its own extra content (rather than as standard port
        rows) can make those connectable too, by returning more here and
        overriding getInputPortCenter() for them. NodeGraphCanvas uses this
        for its drop hit-test.
    */
    virtual int getConnectableInputCount() const { return getVisibleInputCount(); }

    /**
        How many of node.inputs (counted from the front) currently get a
        port dot/label, reserved layout space, and are hit-testable --
        both here and in NodeGraphCanvas's own port-proximity hit-tests
        for starting/completing a connection, so a hidden input can never
        be dragged onto by coordinate alone even though getInputPortCenter()
        itself has no visibility concept and will still compute *some*
        position for it. Defaults to every input -- override only for a
        node type that can hide its own trailing input(s) at runtime (see
        RangeNode's own Mid input for an example). One that hides others
        too (Oscillator) says which in isInputShown(), and here how many
        are left.
    */
    virtual int getVisibleInputCount() const { return (int) node.inputs.size(); }
    virtual bool isInputShown (int index) const { return index < getVisibleInputCount(); }

    /** Whether it can be wired: the shown ones, and any that are drawn somewhere of their own. */
    virtual bool isInputConnectable (int index) const { return index < getConnectableInputCount(); }

    /** Which row a visible input is drawn in, from the top: normally its place
        in the list. For a node that hides some, or shows them in another order. */
    virtual int getInputRow (int index) const { return index; }

    /** How many outputs are drawn (the first ones): a MIDI In hides its values until asked. */
    virtual int getVisibleOutputCount() const { return (int) node.outputs.size(); }

public:
    /** What kind of cable is being dragged on the canvas, so ports that can't take it dim. */
    enum class DragKind { none, signal, midi };
    void setDragKind (DragKind kind);

    /** Whether the cable being dragged could plug into any of this node's (visible) ports. */
    bool hasPortFor (DragKind kind, bool wantInput) const;

    /** An input for the macro menu, and the range it gets when it's linked. */
    virtual macrolinks::Target getMacroTarget (int inputIndex);

    /** The slider, knob or number that sets an input and that a cable could be
        dropped on to move it, or nullptr. Not a Math's numbers: what goes in
        there is worked out as it is, so it goes in the socket. */
    virtual juce::Component* getKnob (int inputIndex) const;

    /** Which input that is for the one at `localPos`, or -1. */
    int getKnobAt (juce::Point<float> localPos) const;

protected:

    /** An input's socket, wherever getInputPortCenter() says it is: for a node
        that draws some of its own. Fades and lights up with the cable being
        dragged as the others do. */
    void drawSocket (juce::Graphics& g, int inputIndex) const;

    /** The macro whose Link button is lit, if this input could take it. */
    const gallium::Macro* armedMacroFor (int inputIndex) const;

    /** Its colour around the socket. */
    static void drawMacroTarget (juce::Graphics& g, juce::Rectangle<float> dot, const gallium::Macro& macro);

    /** Drawn as a block, because the canvas is zoomed far out: see setOverview(). */
    bool isOverview() const noexcept { return overview; }

    /** A port in the overview: drawn as usual while it's big enough to
        tell, a plain square once it's a couple of pixels wide (a node has a
        dozen, and drawing each properly was most of the cost of a node). */
    void drawOverviewPort (juce::Graphics& g, juce::Rectangle<float> dot, juce::Colour colour, bool driven, bool midi = false) const;

    /** What the title bar shows -- the node's type name by default. */
    virtual juce::String getTitleText() const { return node.displayName; }

    /** What the node says when it's drawn as a block, zoomed far out: its name, or something that tells it from the others like it. */
    virtual juce::String getOverviewText() const { return getTitleText(); }

    /** Whether getOverviewText() is something to read rather than a name: smaller and lighter, from the left, and cut short if it's too long. */
    virtual bool isOverviewTextProse() const { return false; }

    /** Standard input-port dot geometry for row `rowIndex` -- for subclasses positioning their own extra port dots consistently. */
    static constexpr float portDotSize = 8.0f;

    /** Extra vertical space (below the ports) a subclass wants for its own controls. */
    virtual int getExtraContentHeight() const { return 0; }

    /** Socket row `row` (0 = the first), across the node's whole width. */
    juce::Rectangle<int> getPortRowArea (int row) const;

    /** Called from resized() with the leftover area below the ports; add your child components' bounds here. */
    virtual void layoutExtraContent (juce::Rectangle<int> area) { juce::ignoreUnused (area); }

    /** Subclasses call this once at the end of their constructor, after adding any of their own child controls. */
    void updateSize();

    /**
        For a resizable node type only (currently just VisualizerNode):
        explicitly sets and persists a custom size, clamped to
        (minCustomWidth, minCustomHeight). Writes straight to
        Node::editorWidth/editorHeight and re-applies via updateSize(), so
        a later updateSize() call (e.g. from something else touching this
        node) keeps using this size rather than recomputing a default one.
    */
    void setEditorSize (int width, int height);

    // Default starting width for a freshly constructed node of a type that
    // doesn't otherwise customize it. Not const: a resizable node type can
    // change its own value (e.g. in its constructor, before the first
    // updateSize() call) to start out wider than the default.
    int nodeWidth = 190;

    static constexpr int minCustomWidth = 160;
    static constexpr int minCustomHeight = 120;
    int minHeight = minCustomHeight; // a type that can usefully be shorter (a Comment) lowers it

private:
    juce::Rectangle<float> portDotBounds (bool isInput, int portIndex) const;
    juce::Rectangle<float> portLabelBounds (bool isInput, int portIndex) const;
    int rowFor (bool isInput, int portIndex) const { return isInput ? getInputRow (portIndex) : portIndex; }
    int getInputPortIndexAt (juce::Point<float> localPos) const;
    int getOutputPortIndexAt (juce::Point<float> localPos) const;
    int getInputAt (juce::Point<float> localPos) const; // by its socket or its name
    int getOutputAt (juce::Point<float> localPos) const; // the same
    int portAreaHeight() const;
    juce::Point<float> localToCanvas (juce::Point<float> localPos) const;

    /** Right-click on an input: what moves it, or which macro turns it. */
    void showPortContextMenu (int inputPortIndex);

    MacroLinkableSlider* sliderFor (int inputIndex) const;
    bool canTakeMacro (int inputIndex) const;
    bool hasPortMenu (int inputIndex) const;

    static constexpr int titleHeight = 28;
    static constexpr int rowHeight = 20;
    static constexpr int rowsTopMargin = 10;
    static constexpr int deleteButtonSize = 18;
    static constexpr int deleteButtonMargin = 6;

    gallium::Node& node;

    juce::TextButton deleteButton { "x" };
    bool selected = false;
    bool overview = false;
    float overviewZoom = 1.0f;

    /** Over the hidden controls in the overview, so that a click is on the
        node, whatever control would have been there. */
    struct OverviewCover : public juce::Component
    {
        explicit OverviewCover (NodeComponent& n) : node (n) { setAlwaysOnTop (true); }
        void mouseDown (const juce::MouseEvent& e) override { pass (e, &NodeComponent::mouseDown); }
        void mouseDrag (const juce::MouseEvent& e) override { pass (e, &NodeComponent::mouseDrag); }
        void mouseUp (const juce::MouseEvent& e) override   { pass (e, &NodeComponent::mouseUp); }
        void pass (const juce::MouseEvent&, void (NodeComponent::*handler) (const juce::MouseEvent&));
        NodeComponent& node;
    };
    OverviewCover overviewCover { *this };
    void paintOverview (juce::Graphics& g);

    // The title's words for the overview, laid out once at overviewTextSize
    // and drawn scaled: laying text out is slow, and zooming redraws every
    // node on every frame.
    struct TitleWord { juce::GlyphArrangement glyphs; float width = 0.0f; };
    std::vector<TitleWord> overviewTitle;
    juce::String overviewTitleText;
    static constexpr float overviewTextSize = 100.0f;
    void drawOverviewTitle (juce::Graphics& g, juce::Rectangle<float> area);
    HoverReveal deleteReveal { *this, deleteButton, [this] { return selected; } }; // x only on hover or selection

    // Canvas ("world") coordinates at the moment a body-drag gesture
    // started -- see mouseDown()/mouseDrag(). Every drag, even of a lone
    // unselected node, goes through Listener::groupDragStarted()/
    // groupDragged() now, since a lone node is just a selection of one;
    // there's no separate single-node code path to keep in sync with the
    // multi-node one.
    juce::Point<float> dragStartCanvasPos;

    Listener* listener = nullptr;
    MacroLinkController* canvasLinks = nullptr;
    bool isDraggingPort = false;
    bool isDraggingNodes = false;
    juce::Point<float> portDownPos;
    int portDownInput = -1; // the input pressed, for midiSocketClicked()
    int justLinkedInput = -1; // by this press, so it does nothing else
    DragKind dragKind = DragKind::none;
};

} // namespace gallium::editor
