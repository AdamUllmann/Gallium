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

    Mouse-wheel zoom glides from the current view to a target view, always
    zooming toward whatever world point is under the cursor (computed off
    the *target* transform, not the mid-animation one, so a fast burst of
    scroll events composes correctly). How far each scroll step zooms, how
    long the glide takes (none at all at 0% smoothness), and its curve are
    user settings (Settings.h), read on every scroll so changes apply at
    once. Panning is intentionally *not* eased -- 1:1 with the mouse, since
    a laggy drag feels disconnected in a way a laggy zoom doesn't. With the
    "scroll wheel pans" setting, the wheel pans (instantly) and
    Ctrl/Cmd + wheel zooms.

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
class NodeGraphEditor : public juce::Component,
                         private juce::Timer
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

    /** Relayed from the canvas -- see NodeGraphCanvas::onError. */
    std::function<void (const juce::String& title, const juce::String& message)> onError;

    /** The view's current pan/zoom, so GraphEditorPanel can restore it when you come back to a graph. */
    struct ViewState { float zoom = 1.0f; juce::Point<float> origin { gallium::canvasWorldCenter, gallium::canvasWorldCenter }; };
    ViewState getViewState() const noexcept { return { targetZoom, targetOrigin }; }
    void setViewState (const ViewState& state);

    /** Rebuilds node components from the graph's current node list -- call after a wholesale graph replacement (e.g. GraphEditorPanel after a text-mode save). Message-thread only. */
    void refreshFromGraph();

    /** Passthrough to the underlying canvas -- see NodeGraphCanvas::getLinkController(). */
    MacroLinkController& getLinkController() noexcept { return canvas.getLinkController(); }

    /** Relayed straight from the underlying canvas -- see NodeGraphCanvas::onRequestDeleteNodeConfirmation. */
    std::function<void (const juce::String& nodeId, const juce::String& nodeName)> onRequestDeleteNodeConfirmation;

    /** Passthrough to the underlying canvas -- see NodeGraphCanvas::deleteNodeConfirmed(). */
    void deleteNodeConfirmed (const juce::String& nodeId) { canvas.deleteNodeConfirmed (nodeId); }

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    void timerCallback() override;
    void applyTransform();
    void showAddNodeMenu (juce::Point<float> screenPos);

    /** This component's own local ("screen") coordinates -> world coordinates, using the *target* transform -- same convention showAddNodeMenu() already used inline before this was pulled out as its own helper. */
    juce::Point<float> screenToWorld (juce::Point<float> screenPos) const;

    static constexpr float minZoom = 0.25f;
    static constexpr float maxZoom = 3.0f;
    static constexpr float zoomSensitivity = 2.5f; // zoom per wheel notch at 100% zoom speed: higher = more
    static constexpr float wheelPanDistance = 600.0f; // screen px panned per unit of wheel delta, when the wheel pans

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

    // The zoom glide in progress: where it started, when, and for how long.
    float glideStartZoom = 1.0f;
    juce::Point<float> glideStartOrigin;
    double glideStartMs = 0.0, glideDurationMs = 0.0;

    // World-space point currently at this component's local (0,0). See the
    // class comment above for why these default to the world's centre
    // rather than (0,0).
    juce::Point<float> currentOrigin { gallium::canvasWorldCenter, gallium::canvasWorldCenter };
    juce::Point<float> targetOrigin { gallium::canvasWorldCenter, gallium::canvasWorldCenter };
};

} // namespace gallium::editor
