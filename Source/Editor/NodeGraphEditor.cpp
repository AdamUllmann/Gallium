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
    freezeZoom();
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
    freezeZoom(); // a drag starts from exactly what's on screen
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
        anchorWorld -= delta;
        applyTransform();
        return;
    }

    const float direction = prefs.invertZoom ? -1.0f : 1.0f;
    targetZoom = juce::jlimit (minZoom, maxZoom,
                               targetZoom * std::pow (2.0f, direction * wheel.deltaY * zoomSensitivity * (float) prefs.zoomSpeed));

    // Anchor the zoom at the cursor, using what's on screen *now*: the world
    // point under the cursor stays under it for the rest of the glide. A
    // re-anchor mid-glide is seamless, since that point is already there.
    anchorScreen = e.position;
    anchorWorld = currentOrigin + e.position / currentZoom;
    targetOrigin = anchorWorld - anchorScreen / targetZoom;

    const double glideSeconds = prefs.zoomSmoothness * gallium::settings::maxZoomGlideMs / 1000.0;
    if (glideSeconds < 0.001) // 0% smoothness: straight there
    {
        frameClock.reset();
        zoomVelocity = 0.0;
        currentZoom = targetZoom;
        currentOrigin = targetOrigin;
        applyTransform();
        return;
    }

    // Linear: a constant rate that covers what's left in one glide time.
    linearZoomRate = std::abs (std::log ((double) targetZoom) - std::log ((double) currentZoom)) / glideSeconds;

    if (frameClock == nullptr)
    {
        lastFrameSeconds = juce::Time::getMillisecondCounterHiRes() / 1000.0;
        frameClock = std::make_unique<juce::VBlankAttachment> (this, [this] (double timestampSeconds)
        {
            const double dt = juce::jlimit (0.0, 0.05, timestampSeconds - lastFrameSeconds); // a stall doesn't become a jump
            lastFrameSeconds = timestampSeconds;
            advanceZoom (dt);
        });
    }
}

bool NodeGraphEditor::keyPressed (const juce::KeyPress& key)
{
    // Linux reports Ctrl+C as 'c', other systems as 'C'.
    const int code = juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) key.getKeyCode());

    if (key.getModifiers().isCommandDown() && code == 'C')
    {
        canvas.copySelectedToClipboard();
        return true;
    }

    if (key.getModifiers().isCommandDown() && code == 'V')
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

    // Nodes grouped by what they're for, each with a dot in the colour its
    // title bar will have. `types` keeps the menu order, so a result maps
    // straight back to a type.
    struct Group { const char* heading; std::vector<gallium::NodeType> types; };
    const std::vector<Group> groups {
        { "Sound",         { gallium::NodeType::oscillator, gallium::NodeType::sampler } },
        { "Effects",       { gallium::NodeType::filter, gallium::NodeType::delay, gallium::NodeType::feedback } },
        { "Modulation",    { gallium::NodeType::envelope, gallium::NodeType::random, gallium::NodeType::range } },
        { "Math & values", { gallium::NodeType::math, gallium::NodeType::constant } },
        { "In & out",      { gallium::NodeType::midiIn, gallium::NodeType::audioInput, gallium::NodeType::audioOutput } },
        { "Display",       { gallium::NodeType::visualizer } },
    };

    const auto dot = [] (juce::Colour colour)
    {
        auto d = std::make_unique<juce::DrawablePath>();
        juce::Path p;
        p.addEllipse (0.0f, 0.0f, 8.0f, 8.0f);
        d->setPath (p);
        d->setFill (colour);
        return d;
    };

    // One sub-menu per group, the group's dot beside its name (the colour
    // of its nodes' title bars, taken from its first node).
    std::vector<gallium::NodeType> types;
    juce::PopupMenu menu;
    const auto addGroup = [&menu, &dot] (const juce::String& heading, juce::PopupMenu sub, juce::Colour colour)
    {
        juce::PopupMenu::Item item (heading);
        item.subMenu = std::make_unique<juce::PopupMenu> (std::move (sub));
        item.image = dot (colour);
        menu.addItem (std::move (item));
    };
    const auto nodeItem = [this, &types, &dot] (juce::PopupMenu& sub, gallium::NodeType type)
    {
        types.push_back (type);
        const bool enabled = canvas.canAddNode (type);
        auto label = gallium::nodeTypeToString (type);
        if (! enabled)
            label += canvas.isShowingSubgraph() ? " (top-level graph only)" : " (only one allowed)";
        sub.addItem (juce::PopupMenu::Item (label)
                         .setID ((int) types.size())
                         .setEnabled (enabled)
                         .setImage (dot (gallium::skin::get().categoryColourFor (gallium::nodeTypeToString (type)))));
    };

    for (const auto& group : groups)
    {
        juce::PopupMenu sub;
        for (const auto type : group.types)
            nodeItem (sub, type);
        addGroup (group.heading, std::move (sub),
                  gallium::skin::get().categoryColourFor (gallium::nodeTypeToString (group.types.front())));
    }

    // Subgraphs, kept apart from ordinary nodes: the boundary nodes (what
    // give a graph its sockets as a subgraph), a new graph, a saved one, or
    // one from a file.
    static constexpr int newGraphItem = 1000, fromFileItem = 1001, savedGraphBase = 2000, voiceBoxItem = 3000; // static: usable inside the async callback below without capturing (MSVC is picky about that)
    std::vector<juce::String> savedIds;

    juce::PopupMenu subgraphs;
    nodeItem (subgraphs, gallium::NodeType::graphInput);
    nodeItem (subgraphs, gallium::NodeType::graphOutput);
    subgraphs.addSeparator();
    subgraphs.addItem (newGraphItem, "New Graph...");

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
    subgraphs.addSubMenu ("Existing Graph", existing, ! savedIds.empty());
    subgraphs.addItem (fromFileItem, "From File...");
    addGroup ("Subgraphs", std::move (subgraphs), gallium::skin::get().categories.subgraph);

    // EXPERIMENT: a voice box (around the selected nodes, if any).
    menu.addSeparator();
    menu.addItem (juce::PopupMenu::Item (canvas.hasSelection() ? "Voice Box Around Selection" : "Voice Box")
                      .setID (voiceBoxItem)
                      .setImage (dot (NodeGraphCanvas::voiceBoxColour())));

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

            if (result == voiceBoxItem)
            {
                safeThis->canvas.addVoiceBoxAt (worldPos);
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

void NodeGraphEditor::advanceZoom (double dt)
{
    // Everything happens in log-zoom, where equal ratios are equal distances.
    const auto& prefs = gallium::settings::get();
    const double glideSeconds = juce::jmax (0.001, prefs.zoomSmoothness * gallium::settings::maxZoomGlideMs / 1000.0);
    const double target = std::log ((double) targetZoom);
    double z = std::log ((double) currentZoom);
    const double before = z;

    switch (prefs.zoomCurve)
    {
        case gallium::settings::ZoomCurve::linear:
        {
            const double step = linearZoomRate * dt;
            z = std::abs (target - z) <= step ? target : z + (target > z ? step : -step);
            zoomVelocity = dt > 0.0 ? (z - before) / dt : 0.0;
            break;
        }

        case gallium::settings::ZoomCurve::easeInOut:
        {
            // A critically damped spring: starts and stops gently, and new
            // notches change its speed smoothly. Settles (99%) in glideSeconds.
            const double omega = 6.64 / glideSeconds;
            const double x0 = z - target, v0 = zoomVelocity, decay = std::exp (-omega * dt);
            z = target + (x0 + (v0 + omega * x0) * dt) * decay;
            zoomVelocity = (v0 - omega * (v0 + omega * x0) * dt) * decay;
            break;
        }

        case gallium::settings::ZoomCurve::easeOut:
        default:
        {
            // Exponential approach: quick at first, settling gently. Settles (99%) in glideSeconds.
            const double tau = glideSeconds / 4.6;
            z = target + (z - target) * std::exp (-dt / tau);
            zoomVelocity = dt > 0.0 ? (z - before) / dt : 0.0;
            break;
        }
    }

    const bool settled = std::abs (target - z) < 1.0e-4 && std::abs (zoomVelocity) < 1.0e-2;
    currentZoom = settled ? targetZoom : (float) std::exp (z);
    currentOrigin = settled ? targetOrigin : anchorWorld - anchorScreen / currentZoom;

    if (settled)
        freezeZoom();

    applyTransform();
}

void NodeGraphEditor::freezeZoom()
{
    frameClock.reset();
    zoomVelocity = 0.0;
    targetZoom = currentZoom;
    targetOrigin = currentOrigin;
}

void NodeGraphEditor::applyTransform()
{
    canvas.setTransform (juce::AffineTransform::scale (currentZoom)
                              .translated (-currentOrigin.x * currentZoom, -currentOrigin.y * currentZoom));
    canvas.repaint();
}

} // namespace gallium::editor
