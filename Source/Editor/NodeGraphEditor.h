#pragma once

#include <JuceHeader.h>
#include "NodeGraphCanvas.h"
#include "../Graph/CanvasGeometry.h"

#include <functional>

namespace gallium::editor
{

/**
    The pannable, zoomable viewport around a NodeGraphCanvas -- this is what
    PluginEditor embeds. Owns the actual pan/zoom *state*; NodeGraphCanvas
    (and everything inside it) just gets a transform derived from that state
    applied to it and otherwise lives in plain, stable "world" coordinates.

    Also handles the right-click "add a node" menu, since it's the one
    component that both receives background right-clicks (NodeGraphCanvas
    passes them through) and can cheaply convert the click position into
    world coordinates for the new node's starting placement. A ctrl/cmd-drag
    on empty canvas space is a rubber-band multi-select instead (a plain
    drag there is already panning -- see mouseDown()), and Ctrl+C/Ctrl+V
    copy/paste the current selection via NodeGraphCanvas -- both delegate
    the actual selection bookkeeping to the canvas, this component just
    supplies screen-space mouse/keyboard handling and the screen<->world
    conversion neither selection nor the add-node menu could do on its own.

    Mouse-wheel zoom glides toward a target zoom, with three properties that
    together keep it smooth (see advanceZoom()):
      - The point under the cursor stays put on *every* frame, not just at
        the ends: the view's origin is derived from the current zoom and a
        fixed anchor (a world point and the screen point it must stay at)
        each frame, rather than gliding origin and zoom separately -- which
        made the view swell away from its top-left corner mid-glide.
      - The zoom follows its target continuously in log space: each wheel
        notch moves the target, and the follower carries on from its
        current speed instead of restarting a curve, so fast scrolling
        flows rather than pulsing; equal ratios take equal time.
      - Frames are driven by the display's refresh (juce::VBlankAttachment)
        and stepped by the real time between them.
    How far a notch zooms, how long the glide takes (none at 0%
    smoothness) and how it moves are user settings (Settings.h), read every
    frame. Panning is intentionally *not* eased -- 1:1 with the mouse,
    since a laggy drag feels disconnected in a way a laggy zoom doesn't;
    starting a drag freezes any glide where it is. With the "scroll wheel
    pans" setting, the wheel pans (instantly) and Ctrl/Cmd + wheel zooms.

    All pan/zoom arithmetic here is done in *this* component's own local
    coordinates, and this component is deliberately never itself
    transformed -- only its canvas child is (see resized()/applyTransform()).
    That keeps "the space the math happens in" stable and unambiguous: if
    this component were transformed too, mouse coordinates delivered to it
    mid-drag would already reflect whatever transform this code is busy
    changing, which self-referentially breaks the arithmetic.

    canvas itself is given a large fixed size at gallium::canvasWorldExtent,
    positioned at (0,0) -- never offset; see CanvasGeometry.h for why that
    position specifically has to stay (0,0). currentOrigin/targetOrigin
    default to gallium::canvasWorldCenter (not (0,0)) so a fresh patch,
    whose default nodes are placed near that same centre by
    GalliumAudioProcessor::buildDefaultPatch(), opens with room to pan in
    every direction rather than starting jammed into one corner of the
    canvas's valid (non-negative) coordinate range.
*/
class NodeGraphEditor : public juce::Component
{
public:
    NodeGraphEditor (gallium::NodeGraph& graphToDisplay, std::function<void()> onGraphChanged,
                     NodeComponentContext context, bool isSubgraphView);

    /** Passthrough to the underlying canvas -- see NodeGraphCanvas::addNewSubgraphAt(). */
    void addNewSubgraphAt (const juce::String& name, juce::Point<float> worldPos) { canvas.addNewSubgraphAt (name, worldPos); }
    void addLinkedSubgraphAt (const juce::String& definitionId, juce::Point<float> worldPos) { canvas.addLinkedSubgraphAt (definitionId, worldPos); }

    /** "Subgraphs > New Graph..." in the add-node menu -- GraphEditorPanel asks for a name, then calls addNewSubgraphAt(). */
    std::function<void (juce::Point<float> worldPos)> onRequestNewGraph;

    /** "Subgraphs > From File..." -- GraphEditorPanel picks and imports a file, then calls addLinkedSubgraphAt(). */
    std::function<void (juce::Point<float> worldPos)> onRequestImportGraph;

    /** "Subgraphs > Effects" -- a built-in effect (an index into effects::builtIn()), placed at worldPos and not wired to anything. */
    std::function<void (int effectIndex, juce::Point<float> worldPos)> onRequestAddEffectAt;

    /** "Add effect before output" (main graph only) -- a built-in effect, put last in the effect chain (Graph/EffectChain.h). */
    std::function<void (int effectIndex)> onRequestAddEffectToChain;

    /** Relayed from the canvas -- see NodeGraphCanvas::onError. */
    std::function<void (const juce::String& title, const juce::String& message)> onError;

    /** The view's current pan/zoom, so GraphEditorPanel can restore it when you come back to a graph. */
    /** Says that something's wrong with the sound, over the canvas; an empty string, that nothing is. */
    void setTrouble (const juce::String& what);

    struct ViewState { float zoom = 1.0f; juce::Point<float> origin { gallium::canvasWorldCenter, gallium::canvasWorldCenter }; };
    ViewState getViewState() const noexcept { return { targetZoom, targetOrigin }; }
    void setViewState (const ViewState& state);

    /** Zooms and pans so everything on the canvas is in view (never above
        100%): the F key and the Fit button. */
    void fitToContent();

    /** fitToContent(), but only if the graph is nearly all out of view: after an undo that brought back another patch, say. */
    void fitIfOutOfView();

    /** Whether the whole graph is in view. */
    bool isShowingEverything() const;

    /** Selects a node that's just been added and brings it into view, with
        what it's wired to if there's room: all of the graph if it was all in
        view before, or else moving no further than that takes. */
    void showNewNode (const juce::String& nodeId, bool wasShowingEverything);

    /** The same for an area: its start, if it's too big to show. */
    void bringIntoView (juce::Rectangle<float> area, bool wasShowingEverything);

    /** Fits now and whenever this is resized, until the view is first
        panned or zoomed: for a graph shown for the first time, which has no
        view of its own to go back to. */
    void fitWhenShown();

    /** Rebuilds node components from the graph's current node list -- call after a wholesale graph replacement (e.g. GraphEditorPanel after a text-mode save). Message-thread only. */
    void refreshFromGraph();

    /** Passthrough to the underlying canvas -- see NodeGraphCanvas::getLinkController(). */
    MacroLinkController& getLinkController() noexcept { return canvas.getLinkController(); }

    /** Relayed straight from the underlying canvas -- see NodeGraphCanvas::onRequestDeleteNodeConfirmation. */
    std::function<void (const juce::String& nodeId, const juce::String& nodeName)> onRequestDeleteNodeConfirmation;

    /** Passthrough to the underlying canvas -- see NodeGraphCanvas::deleteNodeConfirmed(). */
    void deleteNodeConfirmed (const juce::String& nodeId) { canvas.deleteNodeConfirmed (nodeId); }
    void deleteNodesConfirmed (const juce::StringArray& nodeIds) { canvas.deleteNodesConfirmed (nodeIds); }
    juce::String getNodeName (const juce::String& nodeId) const { return canvas.getNodeName (nodeId); }

    /** Delete or Backspace with nodes selected: the selected nodes' ids, for the owner to confirm and delete. */
    std::function<void (const juce::StringArray& nodeIds)> onRequestDeleteSelection;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override; // the "add a node" menu too
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify (const juce::MouseEvent& e, float scaleFactor) override;

    /** Whether the canvas has just been scrolled: what comes next is most
        likely the same swipe, so something passing under the pointer mustn't
        take it over. */
    bool isBeingScrolled() const;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    /** One frame of the zoom glide, `seconds` after the last one. */
    void advanceZoom (double seconds);
    /** Stops any zoom glide where it is (the view doesn't move). */
    void freezeZoom();
    void applyTransform();
    void showAddNodeMenu (juce::Point<float> screenPos, bool isForCable = false);

    /** Jumps to `zoom`, keeping the world point at the view's centre where it is. */
    void zoomAroundCentre (float zoom);

    // Bottom right: zoom out, the zoom (click: 100%), zoom in, and Fit.
    struct ZoomControls : juce::Component
    {
        ZoomControls();
        void paint (juce::Graphics&) override;
        void resized() override;
        juce::TextButton zoomOut { juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) }, percent, zoomIn { "+" }, fit { "Fit" };
    };
    ZoomControls zoomControls;

    // Top middle: what's wrong with the sound, if anything is.
    struct Trouble : juce::Component
    {
        Trouble() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics&) override;
        juce::String text;
    };
    Trouble trouble;
    bool fitPending = false;

    /** This component's own local ("screen") coordinates -> world coordinates, using the *target* transform -- same convention showAddNodeMenu() already used inline before this was pulled out as its own helper. */
    juce::Point<float> screenToWorld (juce::Point<float> screenPos) const;

    /** Whether an area would fit in the view at this zoom, with a little space round it. */
    bool hasRoomFor (juce::Rectangle<float> area) const;

    /** The zoom that shows the whole graph, up to 100%. */
    float zoomToFit() const;

    /** How far out you can zoom: minZoom, or further if the graph is too big to show all of it at that. */
    float lowestZoom() const { return juce::jmin (minZoom, zoomToFit()); }

    static constexpr float minZoom = NodeGraphCanvas::gridFrom;
    static constexpr float maxZoom = 3.0f;
    static constexpr float zoomSensitivity = 2.5f; // zoom per wheel notch at 100% zoom speed: higher = more
    static constexpr float wheelPanDistance = 600.0f; // screen px panned per unit of wheel delta, when the wheel pans

    /** Whether this scroll seems to come from a trackpad rather than a mouse wheel -- see mouseWheelMove(). */
    bool isTrackpadScroll (const juce::MouseWheelDetails& wheel);
    double lastTrackpadScrollMs = -1.0e9;
    double lastScrollMs = -1.0e9; // any scroll that got here

    NodeGraphCanvas canvas;

    bool isPanning = false;
    juce::Point<float> panStartMouse, panStartOrigin;

    // A ctrl/cmd-drag on empty canvas space -- see mouseDown()/mouseDrag().
    // Drawn here, in this component's own (untransformed) screen space,
    // rather than inside canvas: the rectangle should track the cursor
    // directly regardless of the current zoom level, not get scaled along
    // with everything canvas itself draws.
    bool isMarqueeSelecting = false;
    juce::Point<float> marqueeStartScreen, marqueeCurrentScreen;

    float currentZoom = 1.0f;
    float targetZoom = 1.0f;

    // The zoom glide. The anchor is a world point and the screen point it
    // stays at while zooming (the cursor when the last notch arrived); the
    // origin is derived from it and the current zoom every frame.
    juce::Point<float> anchorWorld, anchorScreen;
    double zoomVelocity = 0.0;     // log-zoom per second
    double linearZoomRate = 0.0;   // log-zoom per second, for the Linear setting
    double lastFrameSeconds = 0.0;
    std::unique_ptr<juce::VBlankAttachment> frameClock; // only while gliding

    // World-space point currently at this component's local (0,0). See the
    // class comment above for why these default to the world's centre
    // rather than (0,0).
    juce::Point<float> currentOrigin { gallium::canvasWorldCenter, gallium::canvasWorldCenter };
    juce::Point<float> targetOrigin { gallium::canvasWorldCenter, gallium::canvasWorldCenter };
};

} // namespace gallium::editor
