#pragma once

#include <JuceHeader.h>
#include <unordered_map>
#include "../Graph/NodeGraph.h"
#include "../Graph/Resample.h"
#include "../Graph/NodeTypes.h"
#include "NodeComponent.h"
#include "NodeComponentFactory.h"
#include "MacroLinkController.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace gallium::editor
{

/**
    Hosts one NodeComponent per node in the graph, all positioned in plain
    "world" coordinates (Node::editorPosition). Never moved or resized
    itself once placed by NodeGraphEditor -- pan/zoom is applied entirely as
    a transform on this component from the outside (see NodeGraphEditor).

    Also owns:
      - Drawing every existing cable (read straight from each InputPort's
        live connection state) and the in-progress cable while a port is
        being dragged (see NodeComponent::Listener).
      - Adding new nodes to the graph (addNodeAt()), including the "only one
        Audio Out" rule (canAddNode()).
      - The MacroLinkController every macro-linkable slider on every node
        component here shares (threaded through createNodeComponent()) --
        see MacroLinkableSlider for the actual attach-by-dragging
        mechanism this just supplies the "which macro is armed right now"
        state for.
      - Which nodes are currently selected (selectedNodes -- raw Node*,
        never owning; a node's own deletion scrubs it from here before the
        underlying object goes away, so this can never dangle), and
        everything built on that: dragging the whole selection as one
        rigid group, a rubber-band marquee gesture driven from
        NodeGraphEditor (see beginMarqueeSelect()), and copy/paste via the
        system clipboard, encoded as the same JSON text format used
        everywhere else in this project (see Graph/GraphText.h) rather
        than anything bespoke.

    Any structural graph edit (a new connection, a new node, a paste, a
    deletion) calls onGraphChanged afterward so the audio engine
    republishes a fresh RenderSequence -- see
    GalliumAudioProcessor::notifyGraphChanged(). Selection and dragging on
    their own never do -- neither one changes anything compile() cares
    about, only Node::editorPosition (a pure editor/UI concern) and which
    NodeComponents happen to be highlighted.
*/
class NodeGraphCanvas : public juce::Component,
                         private NodeComponent::Listener,
                         private juce::Timer
{
public:
    /** isSubgraphView: this canvas shows a subgraph's inner graph rather than the root -- an Audio Out can't be added there (only the root's reaches the host). */
    NodeGraphCanvas (gallium::NodeGraph& graphToDisplay, std::function<void()> onGraphChangedCallback,
                     NodeComponentContext context, bool isSubgraphView);
    ~NodeGraphCanvas() override;

    gallium::NodeGraph& getGraph() noexcept { return graph; }

    /** For a node's own controls that change the graph's wiring or sockets:
        redraws everything and tells the editor (which saves, and brings
        Subgraph nodes up to date). */
    void graphChangedByNode()
    {
        refreshFromGraph();
        if (onGraphChanged)
            onGraphChanged();
    }

    /** The same for something only the engine needs to know, such as how many
        voices there are. No node is made again, so one can call this while a
        control of its own is being dragged. */
    void settingChangedByNode()
    {
        if (onGraphChanged)
            onGraphChanged();
    }

    /** A missing file turned up in `folder`: loads the others this graph misses that are there too. */
    void findMissingIn (const juce::File& folder);

    bool isShowingSubgraph() const noexcept { return subgraphView; }
    gallium::Project* getProject() const noexcept { return componentContext.project; }

    /** A node linked to the saved graph `definitionId`, at worldPos. */
    void addLinkedSubgraphAt (const juce::String& definitionId, juce::Point<float> worldPos);

    /** A brand-new (draft) graph called `name` and a node using it, at worldPos. */
    void addNewSubgraphAt (const juce::String& name, juce::Point<float> worldPos);

    /** Shown when adding a subgraph fails (e.g. a broken definition) -- GraphEditorPanel puts it in its message overlay. */
    std::function<void (const juce::String& title, const juce::String& message)> onError;

    /** A new cable was let go in empty space, at `canvasPos`: a chance to add
        something there. The next node that's added is plugged into it, unless
        forgetDroppedCable() is called first. */
    std::function<void (juce::Point<float> canvasPos)> onCableDropped;
    void forgetDroppedCable()
    {
        dropped.reset();
        repaint();
    }

    /** For nodes added from a knob's menu: NodeGraphEditor, which does the scrolling, brings them into view. */
    std::function<bool()> isAllInView;
    std::function<void (juce::Rectangle<float> area, bool wasShowingEverything)> bringIntoView;

    /** Re-reads the graph's current node list and rebuilds child components. Message-thread only. */
    void refreshFromGraph();

    /** False for NodeType::audioOutput once one already exists in the graph, or in a subgraph view; always false for NodeType::subgraph (see addLinkedSubgraphAt()). */
    bool canAddNode (gallium::NodeType type) const;

    /** Creates a node of `type` at `worldPos`, adds it to the graph, and notifies the audio engine. No-op if !canAddNode(type). */
    void addNodeAt (gallium::NodeType type, juce::Point<float> worldPos);

    /** Shared with every MacroLinkableSlider on every node component here -- see MacroToolbar, which arms/disarms this directly. */
    MacroLinkController& getLinkController() noexcept { return linkController; }

    // -- Selection: driven both from here (a node's own mouseDown, via
    // NodeComponent::Listener) and from NodeGraphEditor (background
    // clicks/drags, since a background click is outside every
    // NodeComponent's own bounds and so never reaches this canvas's
    // Listener methods at all).

    /** Deselects everything -- called from NodeGraphEditor on a plain (non-ctrl) click on empty canvas space. */
    void clearSelection();

    /**
        Starts a rubber-band selection gesture -- always additive to
        whatever's already selected (ctrl/cmd-drag is the only gesture
        that reaches this, and ctrl-anything is additive throughout this
        selection model, matching ctrl-clicking one node at a time).
        Snapshots the current selection as the base updateMarqueeSelect()
        adds to, so a shrinking/growing rectangle can be recomputed fresh
        on every call rather than accumulating duplicates or failing to
        release a node the rectangle no longer covers.
    */
    void beginMarqueeSelect();

    /** worldRect is in the same "world" coordinates as Node::editorPosition -- NodeGraphEditor converts from screen space before calling this. */
    void updateMarqueeSelect (juce::Rectangle<float> worldRect);

    // -- Copy/paste, via the system clipboard, as the same JSON text
    // format used for save/load and by the text-mode editor -- see
    // Graph/GraphText.h. Pasting into a Gallium instance from outside
    // (hand-written JSON, or a copy from a different instance) works the
    // same way a normal paste would; pasting something that isn't a
    // recognisable graph snippet is silently a no-op rather than a
    // confusing error dialog.

    /** No-op if nothing is currently selected. */
    void copySelectedToClipboard() const;

    /** Copies the selection, then deletes it without asking: it's on the clipboard, and undo brings it back. */
    void cutSelected();

    /** A copy of the selection just beside it, left out of the clipboard. */
    void duplicateSelected();

    void selectAll();

    /** Fired after a paste or duplicate, for the view to follow where it went. */
    std::function<void()> onInserted;

    /** Takes every cable off the selected nodes. */
    void disconnectSelected();

    /** A right-click on the background: if there's a cable within `reach` of
        worldPos, shows its menu and returns true. */
    bool showCableMenu (juce::Point<float> worldPos, float reach);

    /** Everything on the canvas -- nodes and voice boxes -- in world
        coordinates; empty when there's nothing. For framing the view. */
    juce::Rectangle<float> getContentBounds() const;

    /** Whether there's no more here than in a new patch, comments aside. */
    bool isNearlyEmpty() const;

    /** The selected nodes, in world coordinates; empty when there are none. */
    juce::Rectangle<float> getSelectionBounds() const;

    /**
        Pastes with the group's centre at worldPos, arranged and sized as it
        was copied (text without positions, written by hand, gets a fresh
        layout), and selected, ready to drag into place. An input that was on
        one of this graph's macros is on it again.
    */
    void pasteFromClipboard (juce::Point<float> worldPos);

    /** Fired when a node's own delete button (or a future "delete selection" affordance) is clicked, before anything is actually removed -- GraphEditorPanel shows its own ConfirmationOverlay and calls deleteNodeConfirmed() only if the user confirms. */
    std::function<void (const juce::String& nodeId, const juce::String& nodeName)> onRequestDeleteNodeConfirmation;

    /** "Delete" was chosen for the selection: asks as above, then deleteNodesConfirmed(). */
    std::function<void()> onRequestDeleteSelection;

    /** Actually removes the node (scrubbing it from the current selection first) -- called by GraphEditorPanel once the user has confirmed. */
    void deleteNodeConfirmed (const juce::String& nodeId);

    /** The view's zoom: below overviewBelow, nodes draw as named blocks (NodeComponent::setOverview). */
    void setViewZoom (float zoom);
    static constexpr float overviewBelow = 0.45f;

    /** Zoomed out further than this (Fit, on a very big patch), there's no
        background grid: its dots would be too small to see, and there would
        be a hundred thousand of them to draw. */
    static constexpr float gridFrom = 0.15f;

    /** Whether nodes draw as named blocks now: zoomed out below
        overviewBelow, unless Settings > Navigation > "Simplify nodes when
        zoomed out" is off. */
    bool isOverview() const;

    /** Removes several nodes as one edit (one undo step) -- the Delete key on a selection. */
    void deleteNodesConfirmed (const juce::StringArray& nodeIds);

    /** Selects just this node. Where it is, or empty if there isn't one with that id. */
    juce::Rectangle<float> selectNode (const juce::String& nodeId);

    /** Round every node this one is wired into. */
    juce::Rectangle<float> getBoundsOfFed (const juce::String& nodeId) const;

    /** The selected nodes' ids, in selection order. */
    juce::StringArray getSelectedNodeIds() const;

    /** Display name of a node on this canvas, or empty if there isn't one with that id. */
    juce::String getNodeName (const juce::String& nodeId) const;

    void paint (juce::Graphics& g) override;

    // -- Voice boxes (see NodeGraph::VoiceBox) --

    /** A voice box at worldPos, or around the selected nodes if any are selected. */
    void addVoiceBoxAt (juce::Point<float> worldPos);
    bool hasSelection() const noexcept { return ! selectedNodes.empty(); }
    static juce::Colour voiceBoxColour() { return juce::Colour (0xff35c2a0); }

    // See NodeComponent::mouseWheelMove -- keeps forwarding a wheel event
    // that bubbled up from a node all the way to the viewport that actually
    // handles zoom.
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

private:
    // NodeComponent::Listener
    void portDragStarted (NodeComponent& source, bool fromOutput, int portIndex, juce::Point<float> canvasPos) override;
    void portDragged (juce::Point<float> canvasPos) override;
    void portDragEnded (juce::Point<float> canvasPos) override;
    bool isNodeSelected (NodeComponent& source) const override;
    void selectOnlyNode (NodeComponent& source) override;
    void toggleNodeSelected (NodeComponent& source) override;
    void groupDragStarted() override;
    void groupDragged (juce::Point<float> canvasDelta) override;
    void deleteNodeRequested (NodeComponent& source) override;
    void nodeMenuRequested (NodeComponent& source) override;
    void outputMenuRequested (NodeComponent& source, int outputIndex) override;

    /** Adds "Resample" to a menu, or why this sound can't be. */
    void addResampleItem (juce::PopupMenu& menu, int itemId, const gallium::resample::Sound& sound, const juce::String& text = "Resample") const;
    void resample (const gallium::resample::Sound& sound);

    /** graph.connect(), for a cable drawn by hand. */
    bool connect (const gallium::Node& from, int output, gallium::Node& to, int input);

    // -- Moving a knob (Graph/Modulation.h): from its menu, or a cable dropped on it --
    std::pair<gallium::Node*, int> findInput (const gallium::InputPort& port) const;
    void move (gallium::Node& target, int input, const juce::String& sourceId, int output, const gallium::modulation::Travel& travel);
    void showAdded (const std::vector<gallium::Node*>& nodes, gallium::Node& target, bool sawAll);

    /** The knob a dragged cable would be dropped on: `node` is nullptr if none. */
    struct Knob { NodeComponent* node = nullptr; int input = -1; };
    Knob knobAt (juce::Point<float> canvasPos) const;

    /** The node whose box is uppermost there, of those over `unlessOver` if it's given (which is what comes back if none is). */
    NodeComponent* nodeOnTopAt (juce::Point<float> canvasPos, NodeComponent* unlessOver = nullptr) const;

    struct KnobHighlight : public juce::Component
    {
        KnobHighlight() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override;
    } knobHighlight;

    /** Fades the nodes the engine leaves out (Node::idle), as only a recording needs them. */
    void showIdleNodes();
    static constexpr float idleAlpha = 0.6f;

    /** The selected nodes, the cables between them and any voice box that's
        all among them, as text: the format patches are saved in, plus which
        macros drove their inputs. */
    juce::String getSelectionAsText() const;

    /** Adds what getSelectionAsText() gave (or a graph written by hand), with
        its centre at worldPos, or just beside where it was. */
    void insertFromText (const juce::String& text, std::optional<juce::Point<float>> worldPos);

    void syncSelectionVisuals();
    void removeFromSelection (gallium::Node* n);

    void drawBackgroundGrid (juce::Graphics& g) const;

    /** How a cable shows the signal it carries; see drawCable(). */
    struct CableState
    {
        float peak = 0.0f;  // smoothed peak level, linear (1.0 = 0 dB, audio full scale)
        float phase = 0.0f; // how far its flow dots have travelled, px
        bool value = false; // carrying a value (a frequency, an amount) rather than sound: not metered
        bool midi = false;  // a MIDI cable: lit while a note is held, in the skin's MIDI colour
    };

    /** Draws a cable. With a state, it's drawn as a level meter: brighter
        and warmer the louder its signal (meterColour()), with flow dots;
        without one, plainly (the cable being dragged, or with the cable
        setting off). */
    void drawCable (juce::Graphics& g, juce::Point<float> from, juce::Point<float> to, juce::Colour colour,
                    const CableState* state = nullptr) const;

    /** One into a recording (InputPort::recorded): dashed, as it carries nothing while the patch plays. */
    void drawRecordingCable (juce::Graphics& g, juce::Point<float> from, juce::Point<float> to) const;
    static juce::Path cablePath (juce::Point<float> from, juce::Point<float> to);

    /** A box a cable between these points stays inside, glow included, whatever the cable style: for skipping cables away from a repaint. */
    static juce::Rectangle<float> roughCableBounds (juce::Point<float> from, juce::Point<float> to);

    /** Calls fn for every connection drawn on this canvas, with its end points. */
    void forEachCable (const std::function<void (juce::Point<float> from, juce::Point<float> to,
                                                 const gallium::InputPort&, const gallium::OutputPort&)>& fn) const;

    /** Cable activity: reads each connection's signal level and repaints the cables whose look changed. */
    void timerCallback() override;
    NodeComponent* findComponentFor (gallium::Node* n) const;

    gallium::NodeGraph& graph;
    std::function<void()> onGraphChanged;
    NodeComponentContext componentContext;
    bool subgraphView = false;
    std::vector<std::unique_ptr<NodeComponent>> nodeComponents;
    MacroLinkController linkController;

    // Raw pointers, never owning -- see this class's own comment on why
    // that's safe (deletion always scrubs these first).
    std::vector<gallium::Node*> selectedNodes;
    float viewZoom = 1.0f;
    bool shownOverviewSetting = true; // settings' simplifyZoomedOut when the nodes were last told (see timerCallback())
    std::vector<gallium::Node*> marqueeBaseSelection; // snapshot taken by beginMarqueeSelect()
    std::vector<juce::Point<float>> groupDragStartPositions; // parallel to selectedNodes, snapshot taken by groupDragStarted()

    // Cable activity: each connection's displayed level and flow dots, keyed by the input it feeds.
    std::unordered_map<const gallium::InputPort*, CableState> cableStates;
    double lastActivityTickMs = 0.0;
    double drawnCableThickness = 1.0;

    /**
        What's currently being dragged. `anchor` is always the *fixed* end
        of the wire in progress -- for a drag started on an output, or on an
        already-connected input (see portDragStarted()), that's the output
        end of the wire, even though the latter case is picked up from an
        input; for a drag started on an empty input, it's that input itself.
    */
    struct PendingConnection
    {
        bool active = false;
        gallium::Node* anchorNode = nullptr;
        bool anchorIsOutput = false;
        int anchorPortIndex = -1;
        juce::Point<float> currentPos, startPos;
        bool isNew = false; // not one that was plugged in somewhere
    };

    /** The cable that was let go in empty space, for the next node that's added (see onCableDropped). */
    struct Dropped { juce::String nodeId; int port = 0; bool isOutput = true; };
    std::optional<Dropped> dropped;
    void plugIn (gallium::Node& fresh); // that cable, if there is one
    // MIDI (see midiSocketClicked() and addNodeAt())
    void midiSocketClicked (NodeComponent& source, int inputPortIndex) override;
    gallium::Node* soleMidiIn() const;                    // the graph's only MIDI In, or nullptr (none, or several)
    bool hasArpeggiator() const;
    static juce::String describeNoteSource (const gallium::Node&); // "MIDI In (channel 2, C3 to G8)", "Arpeggiator (up)"

    // While a cable is dragged: what kind it is, and fading what can't take it.
    NodeComponent::DragKind pendingKind() const;
    void showDragTargets();
    void clearDragTargets();

    PendingConnection pending;

    // -- Voice boxes --
    class VoiceBoxHandle;
    std::vector<std::unique_ptr<VoiceBoxHandle>> voiceBoxHandles;
    juce::String voiceBoxSignature; // which nodes each box holds: a change rebuilds the audio
    std::vector<int> shownPlaying;
    juce::String computeVoiceBoxSignature() const;
    void drawVoiceBoxes (juce::Graphics& g) const;
    void refreshVoiceBoxHandles();
    void voiceBoxEdited();
    gallium::NodeGraph::VoiceBox* findVoiceBox (const juce::String& id);
};

} // namespace gallium::editor
