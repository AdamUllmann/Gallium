#include "NodeGraphEditor.h"
#include "Settings.h"
#include "Skin.h"
#include "../Graph/NodeTypes.h"
#include "../Graph/Project.h"

#include <cmath>
#include <functional>
#include <vector>

namespace gallium::editor
{

NodeGraphEditor::NodeGraphEditor (gallium::NodeGraph& graphToDisplay, std::function<void()> onGraphChanged,
                                  NodeComponentContext context, bool isSubgraphView)
    : canvas (graphToDisplay, std::move (onGraphChanged), std::move (context), isSubgraphView)
{
    canvas.onError = [this] (const juce::String& title, const juce::String& message)
    {
        if (onError)
            onError (title, message);
    };

    addAndMakeVisible (canvas);

    // Position MUST stay (0,0) -- see the class comment and CanvasGeometry.h
    // for why. Only the size is large.
    canvas.setBounds (0, 0, (int) gallium::canvasWorldExtent, (int) gallium::canvasWorldExtent);

    canvas.onRequestDeleteNodeConfirmation = [this] (const juce::String& nodeId, const juce::String& nodeName)
    {
        if (onRequestDeleteNodeConfirmation)
            onRequestDeleteNodeConfirmation (nodeId, nodeName);
    };

    // Needed for keyPressed() (Ctrl+C/Ctrl+V) to ever actually fire --
    // grabbed explicitly in mouseDown() below, since JUCE doesn't hand a
    // component keyboard focus just for being clicked on unless it asks.
    setWantsKeyboardFocus (true);
}

void NodeGraphEditor::refreshFromGraph()
{
    canvas.refreshFromGraph();
}

void NodeGraphEditor::setViewState (const ViewState& state)
{
    currentZoom = targetZoom = juce::jlimit (minZoom, maxZoom, state.zoom);
    currentOrigin = targetOrigin = state.origin;
    applyTransform();
}

void NodeGraphEditor::paint (juce::Graphics& g)
{
    g.fillAll (gallium::skin::get().colours.canvas);

    if (isMarqueeSelecting)
    {
        const float x1 = juce::jmin (marqueeStartScreen.x, marqueeCurrentScreen.x);
        const float y1 = juce::jmin (marqueeStartScreen.y, marqueeCurrentScreen.y);
        const float x2 = juce::jmax (marqueeStartScreen.x, marqueeCurrentScreen.x);
        const float y2 = juce::jmax (marqueeStartScreen.y, marqueeCurrentScreen.y);
        const juce::Rectangle<float> rect (x1, y1, x2 - x1, y2 - y1);

        const auto colour = gallium::skin::get().colours.selection;
        g.setColour (colour.withMultipliedAlpha (0.13f));
        g.fillRect (rect);
        g.setColour (colour);
        g.drawRect (rect, 1.0f);
    }
}

void NodeGraphEditor::resized()
{
    // canvas's bounds are fixed (see the constructor) and don't depend on
    // this viewport's size -- only the transform does.
    applyTransform();
}

void NodeGraphEditor::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus(); // so a subsequent Ctrl+C/Ctrl+V (see keyPressed()) actually reaches this component

    if (e.mods.isPopupMenu())
    {
        showAddNodeMenu (e.position);
        return;
    }

    if (e.mods.isCommandDown())
    {
        // A rubber-band multi-select -- a plain drag here is already
        // panning (see below), so ctrl/cmd is what distinguishes the two,
        // matching ctrl-click's own role for selecting individual nodes
        // one at a time.
        isMarqueeSelecting = true;
        marqueeStartScreen = e.position;
        marqueeCurrentScreen = e.position;
        canvas.beginMarqueeSelect();
        repaint();
        return;
    }

    // A plain click on empty space deselects everything -- distinguishes
    // "start a fresh pan" from "keep working with my current selection",
    // which both ctrl-drag (marquee) and ctrl-clicking a node preserve
    // instead.
    canvas.clearSelection();

    isPanning = true;
    panStartMouse = e.position;
    panStartOrigin = targetOrigin;
}

void NodeGraphEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (isMarqueeSelecting)
    {
        marqueeCurrentScreen = e.position;

        const auto worldStart = screenToWorld (marqueeStartScreen);
        const auto worldCurrent = screenToWorld (marqueeCurrentScreen);
        const float x1 = juce::jmin (worldStart.x, worldCurrent.x);
        const float y1 = juce::jmin (worldStart.y, worldCurrent.y);
        const float x2 = juce::jmax (worldStart.x, worldCurrent.x);
        const float y2 = juce::jmax (worldStart.y, worldCurrent.y);

        canvas.updateMarqueeSelect (juce::Rectangle<float> (x1, y1, x2 - x1, y2 - y1));
        repaint();
        return;
    }

    if (! isPanning)
        return;

    const auto screenDelta = e.position - panStartMouse;
    const auto worldDelta = screenDelta / targetZoom;

    targetOrigin = panStartOrigin - worldDelta;
    currentOrigin = targetOrigin; // direct 1:1 while dragging -- no easing lag

    if (isTimerRunning()) // finish any zoom glide now, so it doesn't fight the drag
    {
        stopTimer();
        currentZoom = targetZoom;
    }

    applyTransform();
}

void NodeGraphEditor::mouseUp (const juce::MouseEvent&)
{
    if (isMarqueeSelecting)
    {
        isMarqueeSelecting = false;
        repaint(); // clears the rectangle itself; the selection it produced stays as-is
        return;
    }

    isPanning = false;
}

void NodeGraphEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto& prefs = gallium::settings::get();

    if (prefs.scrollAction == gallium::settings::ScrollAction::pan && ! e.mods.isCommandDown())
    {
        // Pan instantly, by the same amount whatever the zoom; shift a
        // zoom glide in progress along with it so the two don't fight.
        const juce::Point<float> delta (wheel.deltaX * wheelPanDistance / targetZoom,
                                        wheel.deltaY * wheelPanDistance / targetZoom);
        targetOrigin -= delta;
        currentOrigin -= delta;
        glideStartOrigin -= delta;
        applyTransform();
        return;
    }

    const float direction = prefs.invertZoom ? -1.0f : 1.0f;
    const float newTargetZoom =
        juce::jlimit (minZoom, maxZoom, targetZoom * std::pow (2.0f, direction * wheel.deltaY * zoomSensitivity * (float) prefs.zoomSpeed));

    // Keep whatever world point is currently under the mouse fixed on
    // screen as zoom changes. Based on the *target* transform, not the
    // currently-animating one, so a burst of scroll events composes
    // correctly instead of fighting the in-progress easing.
    const auto worldUnderMouse = targetOrigin + e.position / targetZoom;
    targetZoom = newTargetZoom;
    targetOrigin = worldUnderMouse - e.position / targetZoom;

    // A new glide from wherever the view is right now to the new target.
    glideDurationMs = prefs.zoomSmoothness * gallium::settings::maxZoomGlideMs;
    if (glideDurationMs < 1.0)
    {
        stopTimer();
        currentZoom = targetZoom;
        currentOrigin = targetOrigin;
        applyTransform();
        return;
    }

    glideStartZoom = currentZoom;
    glideStartOrigin = currentOrigin;
    glideStartMs = juce::Time::getMillisecondCounterHiRes();

    if (! isTimerRunning())
        startTimerHz (60);
}

bool NodeGraphEditor::keyPressed (const juce::KeyPress& key)
{
    if (key.getModifiers().isCommandDown() && key.isKeyCode ('C'))
    {
        canvas.copySelectedToClipboard();
        return true;
    }

    if (key.getModifiers().isCommandDown() && key.isKeyCode ('V'))
    {
        // Pastes centred on wherever the middle of the current view
        // happens to be, not literally under the mouse -- simpler, and
        // avoids a paste landing somewhere unexpected if the cursor
        // isn't actually over the canvas when the shortcut is pressed.
        canvas.pasteFromClipboard (screenToWorld (getLocalBounds().getCentre().toFloat()));
        return true;
    }

    return false;
}

juce::Point<float> NodeGraphEditor::screenToWorld (juce::Point<float> screenPos) const
{
    return targetOrigin + screenPos / targetZoom;
}

void NodeGraphEditor::showAddNodeMenu (juce::Point<float> screenPos)
{
    const auto worldPos = screenToWorld (screenPos);

    const std::vector<gallium::NodeType> types {
        gallium::NodeType::oscillator,  gallium::NodeType::constant,     gallium::NodeType::audioOutput,
        gallium::NodeType::audioInput,  gallium::NodeType::math,         gallium::NodeType::filter,
        gallium::NodeType::range,       gallium::NodeType::delay,       gallium::NodeType::feedback,
        gallium::NodeType::sampler,     gallium::NodeType::visualizer,  gallium::NodeType::random,
        gallium::NodeType::graphInput,  gallium::NodeType::graphOutput
    };

    juce::PopupMenu menu;
    for (int i = 0; i < (int) types.size(); ++i)
    {
        const auto type = types[(size_t) i];

        if (type == gallium::NodeType::graphInput)
            menu.addSeparator(); // the boundary nodes, grouped: they're what give a graph its sockets as a subgraph

        const bool enabled = canvas.canAddNode (type);
        auto label = gallium::nodeTypeToString (type);
        if (! enabled)
            label += canvas.isShowingSubgraph() ? " (top-level graph only)" : " (only one allowed)";
        menu.addItem (i + 1, label, enabled);
    }

    // Subgraphs, kept apart from ordinary nodes: a new graph, a saved one,
    // or one from a file.
    static constexpr int newGraphItem = 1000, fromFileItem = 1001, savedGraphBase = 2000; // static: usable inside the async callback below without capturing (MSVC is picky about that)
    std::vector<juce::String> savedIds;

    menu.addSeparator();
    menu.addSectionHeader ("Subgraphs");
    menu.addItem (newGraphItem, "New Graph...");

    juce::PopupMenu existing;
    if (auto* project = canvas.getProject())
    {
        for (auto* def : project->getLibrary().getSavedSortedByName())
        {
            const int uses = project->countInstances (def->id);
            existing.addItem (savedGraphBase + (int) savedIds.size(),
                              def->name + (uses > 0 ? "  (" + juce::String (uses) + " in use)" : juce::String()));
            savedIds.push_back (def->id);
        }
    }
    menu.addSubMenu ("Existing Graph", existing, ! savedIds.empty());
    menu.addItem (fromFileItem, "From File...");

    const auto globalPos = localPointToGlobal (screenPos.roundToInt());

    // SafePointer guards against the editor window closing while the async
    // menu is still open -- the callback can fire well after this function
    // returns, so `this` (and therefore `canvas`) might not exist anymore.
    menu.showMenuAsync (
        juce::PopupMenu::Options().withTargetScreenArea (juce::Rectangle<int> (globalPos.x, globalPos.y, 1, 1)),
        [safeThis = juce::Component::SafePointer<NodeGraphEditor> (this), types, worldPos, savedIds] (int result)
        {
            if (safeThis == nullptr || result <= 0)
                return;

            if (result == newGraphItem)
            {
                if (safeThis->onRequestNewGraph)
                    safeThis->onRequestNewGraph (worldPos);
                return;
            }

            if (result == fromFileItem)
            {
                if (safeThis->onRequestImportGraph)
                    safeThis->onRequestImportGraph (worldPos);
                return;
            }

            if (result >= savedGraphBase && result < savedGraphBase + (int) savedIds.size())
            {
                safeThis->canvas.addLinkedSubgraphAt (savedIds[(size_t) (result - savedGraphBase)], worldPos);
                return;
            }

            if (result > (int) types.size())
                return;

            safeThis->canvas.addNodeAt (types[(size_t) (result - 1)], worldPos);
        });
}

void NodeGraphEditor::timerCallback()
{
    const double t = glideDurationMs > 0.0 ? (juce::Time::getMillisecondCounterHiRes() - glideStartMs) / glideDurationMs : 1.0;
    const auto p = (float) gallium::settings::applyZoomCurve (gallium::settings::get().zoomCurve, t);

    currentZoom = glideStartZoom + (targetZoom - glideStartZoom) * p;
    currentOrigin = glideStartOrigin + (targetOrigin - glideStartOrigin) * p;

    if (t >= 1.0)
    {
        currentZoom = targetZoom;
        currentOrigin = targetOrigin;
        stopTimer();
    }

    applyTransform();
}

void NodeGraphEditor::applyTransform()
{
    canvas.setTransform (juce::AffineTransform::scale (currentZoom)
                              .translated (-currentOrigin.x * currentZoom, -currentOrigin.y * currentZoom));
    canvas.repaint();
}

} // namespace gallium::editor
