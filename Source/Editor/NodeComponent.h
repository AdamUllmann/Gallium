#pragma once

#include "MacroLinks.h"
#include <JuceHeader.h>
#include "../Graph/Node.h"
#include "GalliumLookAndFeel.h"

#include <initializer_list>
#include <utility>
#include <vector>

namespace gallium::editor
{

class MacroLinkableSlider;
class UnitBox;

/**
    The visual representation of a single Node on the graph canvas: a
    rounded box with a title bar (a delete button at its own top-right,
    mirroring the name at top-left), a line per input and output, and
    (optionally, via subclassing) the rest of that node's controls.

    Every node is laid out the same way, so that knowing one is knowing them
    all. From the top:

      1. The sockets, all together: inputs down the left, outputs down the right.
         An input that can also be set by hand has its number, in a box, and its
         knob on the same line (addSetting()), so nothing is on a node twice.
         They're in the same places whatever else is shown: anything that comes
         and goes is below those that stay.
      2. What kind it is, as buttons: a waveform, LP HP BP, Soft Tube Hard Fold.
      3. Its picture.
      4. Ticks, and anything else that has no socket (nameLine()).

    Knobs are for what has a range. A number in a box without one is a count, or
    can be anything. A unit that can be chosen is a button in the box (UnitBox).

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

    /** Turns the node off or on (gallium::Node::off), as the switch in its title bar does. */
    void setOff (bool shouldBeOff);
    /** Shows it as it is, after something else did that. */
    void showSwitch();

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

    /** For a node whose inputs aren't shown in the list's order: the lowest are at
        the top, and those with the same number are in that order. */
    virtual int getInputRow (int index) const { return index; }

    /** What an input is called on the node, when its own name isn't enough there. */
    virtual juce::String getInputName (int index) const { return node.inputs[(size_t) index]->getLabel(); }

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

    /** Whether an input has a knob here but shows no socket until something's plugged into it, and can
        show an empty one when it's asked for. */
    virtual bool canShowSocket (int inputIndex) const { juce::ignoreUnused (inputIndex); return false; }
    virtual void showSocket (int inputIndex, bool shouldBeShown) { juce::ignoreUnused (inputIndex, shouldBeShown); }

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

    /** How strongly to draw what a subclass draws itself: faintly while the node's off. */
    float getStrength() const noexcept { return shownOff ? offAlpha : 1.0f; }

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

    // -- Settings: an input's number and knob, on the line of its socket --

    /** Puts `slider` on the line of the input it sets, as a knob with its number in
        a box beside it. Once for each, in the constructor: from then on it's there
        whenever its socket is, and the socket's name is its name. With `unit`, its
        unit is a button inside the box. */
    void addSetting (MacroLinkableSlider& slider, UnitBox* unit = nullptr);

    /** The same for one without a socket: a subclass gives it a line of its own
        with layoutSetting(), in layoutExtraContent(). Or for any other slider that
        sets `input`. */
    void addKnob (juce::Slider& slider, UnitBox* unit = nullptr, int input = -1);
    void layoutSetting (juce::Slider& slider, juce::Rectangle<int> line);

    static constexpr int settingHeight = 26; // of a line with a knob
    static constexpr int rowHeight = 20;     // of one without
    static constexpr int settingBoxWidth = 64;

    // Where two ticks share a line, the second starts here.
    static constexpr int secondTick = 116;

    /** Where those lines end, for a node with something else to the right of them. */
    int settingsRight = 0; // 0: at its right edge

    /** The line an input or an output is on, across the node's whole width. */
    juce::Rectangle<int> getInputLine (int index) const;
    juce::Rectangle<int> getOutputLine (int index) const;

    /** How many outputs go down the right from the top, with the knobs clear of
        them. Any others are under the inputs instead: ones that are only there when
        they're asked for, and shouldn't move the rest. */
    virtual int getOutputsOnTop() const { return getVisibleOutputCount(); }

    /** A small mark in this colour goes before an input's name, unless it's transparent. */
    virtual juce::Colour getInputMark (int index) const { juce::ignoreUnused (index); return {}; }

    /** A name at the left of a line, as a socket's is, for something without one.
        Call it in layoutExtraContent(), which starts with none. */
    void nameLine (juce::Rectangle<int> line, const juce::String& name);

    /** The same, with `control` at the right of it. */
    void nameLine (juce::Rectangle<int> line, const juce::String& name, juce::Component& control, int width);

    /** Shares `row` out evenly between `parts`. */
    static void shareRow (juce::Rectangle<int> row, std::initializer_list<juce::Component*> parts, int gap = 4);

    /** Extra vertical space (below the sockets) a subclass wants for its own controls. */
    virtual int getExtraContentHeight() const { return 0; }

    /** Called from resized() with the leftover area below the sockets; add your child components' bounds here. */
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

    static constexpr int minCustomWidth = 160;
    static constexpr int minCustomHeight = 120;
    int minHeight = minCustomHeight; // a type that can usefully be shorter (a Comment) lowers it

private:
    juce::Rectangle<float> portDotBounds (bool isInput, int portIndex) const;
    juce::Rectangle<float> portLabelBounds (bool isInput, int portIndex) const;
    int getInputPortIndexAt (juce::Point<float> localPos) const;
    int getOutputPortIndexAt (juce::Point<float> localPos) const;
    int getInputAt (juce::Point<float> localPos) const; // by its socket or its name
    int getOutputAt (juce::Point<float> localPos) const; // the same
    int portAreaHeight() const;

    // Where the inputs' lines are: worked out whenever the node is laid out,
    // since what's shown, and so how tall it is, only changes with that.
    void measureLines();
    struct Line { int top = 0, height = rowHeight; };
    std::vector<Line> inputLines;
    int inputsBottom = titleHeight + rowsTopMargin;

    struct Knob { juce::Slider* slider = nullptr; UnitBox* unit = nullptr; int input = -1; };
    std::vector<Knob> knobs;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> lineNames; // see nameLine()
    const Knob* knobFor (int inputIndex) const; // the one on its line, if it has one
    bool isInUse (int inputIndex) const; // or it's something else that sets it, or nothing would come of setting it
    juce::Point<float> localToCanvas (juce::Point<float> localPos) const;

    /** Right-click on an input: what moves it, or which macro turns it. */
    void showPortContextMenu (int inputPortIndex);

    MacroLinkableSlider* sliderFor (int inputIndex) const;
    bool canTakeMacro (int inputIndex) const;
    bool hasPortMenu (int inputIndex) const;

    static constexpr int titleHeight = 28;
    static constexpr int rowsTopMargin = 8;
    static constexpr int gapBelowSockets = 4;
    static constexpr int deleteButtonSize = 18;
    static constexpr int deleteButtonMargin = 6;

    gallium::Node& node;

    juce::TextButton deleteButton { "x" };

    // On the other side from the x, so that missing one doesn't press the other.
    struct SwitchButton : public juce::Button
    {
        explicit SwitchButton (NodeComponent& n) : juce::Button ({}), owner (n) {}
        void paintButton (juce::Graphics& g, bool isMouseOver, bool isDown) override;
        NodeComponent& owner;
    };
    SwitchButton switchButton { *this };
    static constexpr int switchSize = 18;
    bool shownOff = false;
    bool hasSwitch() const noexcept { return node.canBeOff(); }
    void updateFading(); // of the controls: in the overview, and while it's off
    static constexpr float offAlpha = 0.4f;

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
