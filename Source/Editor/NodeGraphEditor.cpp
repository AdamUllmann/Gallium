#include "NodeGraphEditor.h"
#include "../Graph/EffectLibrary.h"
#include "Logo.h"
#include "MenuPlacement.h"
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
    canvas.onCableDropped = [this] (juce::Point<float> canvasPos) { showAddNodeMenu (getLocalPoint (&canvas, canvasPos), true); };
    canvas.isAllInView = [this] { return isShowingEverything(); };
    canvas.bringIntoView = [this] (juce::Rectangle<float> area, bool wasShowingEverything)
    {
        if (wasShowingEverything || hasRoomFor (area))
            return bringIntoView (area, wasShowingEverything);

        // Out as far as it takes, but not so far that you can't see what's what: then it stays with the knob.
        constexpr float space = 48.0f;
        const float zoom = juce::jmin (((float) getWidth() - space) / area.getWidth(), ((float) getHeight() - space) / area.getHeight());
        if (zoom >= 0.5f)
            setViewState ({ zoom, area.getCentre() - juce::Point<float> ((float) getWidth(), (float) getHeight()) * (0.5f / zoom) });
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

    canvas.onInserted = [this]
    {
        const auto inView = juce::Rectangle<float> (screenToWorld ({}), screenToWorld (getLocalBounds().getBottomRight().toFloat()));
        if (! inView.contains (canvas.getSelectionBounds().getCentre()))
            fitToContent();
    };

    canvas.onRequestDeleteSelection = [this]
    {
        if (onRequestDeleteSelection)
            onRequestDeleteSelection (canvas.getSelectedNodeIds());
    };

    // Needed for keyPressed() (Ctrl+C/Ctrl+V) to ever actually fire --
    // grabbed explicitly in mouseDown() below, since JUCE doesn't hand a
    // component keyboard focus just for being clicked on unless it asks.
    setWantsKeyboardFocus (true);

    zoomControls.zoomOut.onClick = [this] { zoomAroundCentre (targetZoom / 1.25f); };
    zoomControls.zoomIn.onClick = [this] { zoomAroundCentre (targetZoom * 1.25f); };
    zoomControls.percent.onClick = [this] { zoomAroundCentre (1.0f); };
    zoomControls.fit.onClick = [this] { fitToContent(); };
    addAndMakeVisible (zoomControls); // after the canvas: on top of it, and not zoomed with it
    addChildComponent (trouble);
}

void NodeGraphEditor::setTrouble (const juce::String& what)
{
    if (what == trouble.text)
        return;
    trouble.text = what;
    trouble.setVisible (what.isNotEmpty());
    resized();
    trouble.repaint();
}

void NodeGraphEditor::Trouble::paint (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    const auto area = getLocalBounds().toFloat().reduced (0.75f);
    g.setColour (skin.colours.dialog);
    g.fillRoundedRectangle (area, skin.shape.controlCorner);
    g.setColour (skin.colours.warning);
    g.drawRoundedRectangle (area, skin.shape.controlCorner, 1.5f);
    g.setColour (skin.colours.text);
    g.setFont (juce::Font (juce::FontOptions (13.5f)));
    g.drawFittedText (text, getLocalBounds().reduced (12, 4), juce::Justification::centred, 2);
}

// -- Zoom controls ------------------------------------------------------------

NodeGraphEditor::ZoomControls::ZoomControls()
{
    zoomOut.setTooltip ("Zoom out");
    zoomIn.setTooltip ("Zoom in");
    percent.setTooltip ("The zoom. Click for 100%");
    fit.setTooltip ("Fit the whole graph in view (F)");
    for (auto* b : { &zoomOut, &percent, &zoomIn, &fit })
    {
        b->getProperties().set ("skinRole", "toolbar");
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }
}

void NodeGraphEditor::ZoomControls::paint (juce::Graphics& g)
{
    const auto& s = gallium::skin::get();
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const float corner = juce::jmin (s.shape.controlCorner + 2.0f, r.getHeight() / 2.0f);
    g.setColour (s.colours.dialog.withAlpha (0.92f));
    g.fillRoundedRectangle (r, corner);
    g.setColour (s.colours.menuBorder);
    g.drawRoundedRectangle (r, corner, 1.0f);
}

void NodeGraphEditor::ZoomControls::resized()
{
    auto r = getLocalBounds().reduced (3);
    zoomOut.setBounds (r.removeFromLeft (26));
    percent.setBounds (r.removeFromLeft (52));
    zoomIn.setBounds (r.removeFromLeft (26));
    r.removeFromLeft (2);
    fit.setBounds (r);
}

void NodeGraphEditor::zoomAroundCentre (float zoom)
{
    fitPending = false;
    const auto centre = getLocalBounds().getCentre().toFloat();
    const auto world = screenToWorld (centre);
    freezeZoom();
    currentZoom = targetZoom = juce::jlimit (lowestZoom(), maxZoom, zoom);
    currentOrigin = targetOrigin = world - centre / currentZoom;
    applyTransform();
}

void NodeGraphEditor::fitWhenShown()
{
    fitPending = true;
    if (! getLocalBounds().isEmpty())
        resized();
}

/** Where the graph goes when it's fitted: a margin all round, and room for the zoom controls at the bottom. */
static juce::Rectangle<float> fitArea (juce::Rectangle<int> view)
{
    return view.toFloat().withTrimmedBottom (28.0f).reduced (32.0f);
}

float NodeGraphEditor::zoomToFit() const
{
    const auto content = canvas.getContentBounds();
    const auto room = fitArea (getLocalBounds());
    if (content.isEmpty() || room.isEmpty())
        return 1.0f;

    return juce::jmin (1.0f, room.getWidth() / content.getWidth(), room.getHeight() / content.getHeight());
}

void NodeGraphEditor::fitToContent()
{
    const auto content = canvas.getContentBounds();
    const auto room = fitArea (getLocalBounds());
    if (content.isEmpty() || room.isEmpty())
        return;

    const float zoom = zoomToFit();

    freezeZoom();
    currentZoom = targetZoom = zoom;
    currentOrigin = targetOrigin = content.getCentre() - room.getCentre() / zoom;
    applyTransform();
}

void NodeGraphEditor::fitIfOutOfView()
{
    const auto content = canvas.getContentBounds();
    const juce::Rectangle<float> view (screenToWorld ({}), screenToWorld (getLocalBounds().getBottomRight().toFloat()));
    const auto seen = content.getIntersection (view);
    const float most = juce::jmin (content.getWidth(), view.getWidth()) * juce::jmin (content.getHeight(), view.getHeight());
    if (seen.getWidth() * seen.getHeight() < 0.1f * most)
        fitToContent();
}

bool NodeGraphEditor::isShowingEverything() const
{
    const juce::Rectangle<float> view (screenToWorld ({}), screenToWorld (getLocalBounds().getBottomRight().toFloat()));
    return view.contains (canvas.getContentBounds());
}

void NodeGraphEditor::showNewNode (const juce::String& nodeId, bool wasShowingEverything)
{
    auto area = canvas.selectNode (nodeId);
    if (area.isEmpty())
        return;
    if (const auto more = area.getUnion (canvas.getBoundsOfFed (nodeId)); hasRoomFor (more))
        area = more;
    bringIntoView (area, wasShowingEverything);
}

bool NodeGraphEditor::hasRoomFor (juce::Rectangle<float> area) const
{
    const float space = 48.0f;
    return area.getWidth() * targetZoom + space <= (float) getWidth() && area.getHeight() * targetZoom + space <= (float) getHeight();
}

void NodeGraphEditor::bringIntoView (juce::Rectangle<float> area, bool wasShowingEverything)
{
    if (wasShowingEverything)
    {
        if (! isShowingEverything())
            fitToContent();
        return;
    }

    const juce::Rectangle<float> view (screenToWorld ({}), screenToWorld (getLocalBounds().getBottomRight().toFloat()));
    area = area.expanded (24.0f / targetZoom);

    auto origin = targetOrigin;
    const auto moveIn = [] (float& at, float shown, float from, float to)
    {
        at = juce::jmin (juce::jmax (at, to - shown), from); // its start, if it doesn't fit
    };
    moveIn (origin.x, view.getWidth(), area.getX(), area.getRight());
    moveIn (origin.y, view.getHeight(), area.getY(), area.getBottom());
    if (origin != targetOrigin)
        setViewState ({ targetZoom, origin });
}

void NodeGraphEditor::refreshFromGraph()
{
    canvas.refreshFromGraph();
}

void NodeGraphEditor::setViewState (const ViewState& state)
{
    fitPending = false;
    freezeZoom();
    currentZoom = targetZoom = juce::jlimit (lowestZoom(), maxZoom, state.zoom);
    currentOrigin = targetOrigin = state.origin;
    applyTransform();
}

void NodeGraphEditor::paint (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    g.fillAll (skin.colours.canvas);

    // The logo, faintly, behind everything on the canvas. It stays in the
    // middle of the view as you pan and zoom. In the skin's text colour, so
    // it shows on light skins as well as dark ones; how strongly is a
    // setting, and 0 hides it.
    if (const auto strength = (float) gallium::settings::get().canvasLogo; strength > 0.0f)
    {
        const auto area = getLocalBounds().toFloat();
        const float side = juce::jmin (area.getWidth(), area.getHeight()) * 0.55f;
        g.beginTransparencyLayer (strength);
        logo::drawSilhouette (g, juce::Rectangle<float> (side, side).withCentre (area.getCentre()), skin.colours.text);
        g.endTransparencyLayer();
    }

    // How to add to it, while there's little here. Behind the nodes, and left
    // out of a window too narrow for it beside the zoom controls.
    if (canvas.isNearlyEmpty())
    {
        const juce::String hint ("Right-click or double-click the canvas to add a node. Drag from an output to an input or a knob to connect them.");
        const juce::Font font (juce::FontOptions (12.0f));
        const auto room = getLocalBounds().removeFromBottom (40).withTrimmedRight (190).withTrimmedLeft (10);
        if (juce::GlyphArrangement::getStringWidth (font, hint) <= (float) room.getWidth())
        {
            g.setFont (font);
            g.setColour (skin.colours.textDim);
            g.drawText (hint, room, juce::Justification::centred, false);
        }
    }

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

    if (trouble.isVisible())
    {
        const int wide = juce::roundToInt (juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (13.5f)), trouble.text)) + 32;
        const int width = juce::jmin (wide, getWidth() - 24);
        trouble.setBounds ((getWidth() - width) / 2, 12, width, width < wide ? 48 : 32);
    }
    zoomControls.setBounds (getLocalBounds().removeFromBottom (40).removeFromRight (180).reduced (10, 6));

    // Until you first pan or zoom, the view keeps the graph framed as the
    // window settles into its size (it's laid out more than once).
    if (fitPending && ! getLocalBounds().isEmpty())
        fitToContent();
}

void NodeGraphEditor::mouseDown (const juce::MouseEvent& e)
{
    fitPending = false;
    grabKeyboardFocus(); // so a subsequent Ctrl+C/Ctrl+V (see keyPressed()) actually reaches this component

    if (e.mods.isPopupMenu())
    {
        if (! canvas.showCableMenu (screenToWorld (e.position), 7.0f / targetZoom))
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

void NodeGraphEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() && ! e.mods.isCommandDown())
        showAddNodeMenu (e.position);
}

void NodeGraphEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    fitPending = false;
    lastScrollMs = juce::Time::getMillisecondCounterHiRes();
    const auto& prefs = gallium::settings::get();

    // Scrolling pans or zooms (Settings > Navigation > Scroll wheel). On
    // "Trackpad pans, mouse wheel zooms" it depends on where the scroll
    // came from. Ctrl/Cmd + scroll always zooms; that's also how Windows
    // sends a pinch on a precision touchpad.
    bool pans = false;
    switch (prefs.scrollAction)
    {
        case gallium::settings::ScrollAction::automatic: pans = isTrackpadScroll (wheel) && ! e.mods.isCommandDown(); break;
        case gallium::settings::ScrollAction::pan:       pans = ! e.mods.isCommandDown(); break;
        case gallium::settings::ScrollAction::zoom:      pans = false; break;
    }

    if (pans)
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
    targetZoom = juce::jlimit (lowestZoom(), maxZoom,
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

bool NodeGraphEditor::isBeingScrolled() const
{
    return juce::Time::getMillisecondCounterHiRes() - lastScrollMs < 300.0;
}

bool NodeGraphEditor::isTrackpadScroll (const juce::MouseWheelDetails& wheel)
{
    // macOS says so (a trackpad, or a Magic Mouse, scrolls with precise
    // deltas). Windows and Linux don't, but a trackpad gives itself away
    // by scrolling sideways, or by steps finer than a wheel's notch: one
    // notch is 60/256 as JUCE reports it on Windows, 50/256 on Linux.
    const auto offNotch = [] (float delta)
    {
        if (std::abs (delta) < 1.0e-6f)
            return false;
        const auto onMultipleOf = [delta] (float notch)
        {
            const float steps = std::abs (delta) / notch;
            return std::abs (steps - std::round (steps)) < 0.01f;
        };
        return ! onMultipleOf (60.0f / 256.0f) && ! onMultipleOf (50.0f / 256.0f);
    };

    const double now = juce::Time::getMillisecondCounterHiRes();
    if (wheel.isSmooth || std::abs (wheel.deltaX) > 1.0e-6f || offNotch (wheel.deltaY))
        lastTrackpadScrollMs = now;

    // One gesture's events stay together, even one that happens to land on
    // a whole notch: anything soon after trackpad scrolling counts as it.
    return now - lastTrackpadScrollMs < 300.0;
}

void NodeGraphEditor::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    // A pinch zooms straight away, with no glide, so the canvas stays
    // under the fingers; the point between them stays where it is.
    fitPending = false;
    const float zoom = juce::jlimit (lowestZoom(), maxZoom, currentZoom * scaleFactor); // from where it is now, even mid-glide

    anchorScreen = e.position;
    anchorWorld = currentOrigin + e.position / currentZoom;
    frameClock.reset();
    zoomVelocity = 0.0;
    currentZoom = targetZoom = zoom;
    currentOrigin = targetOrigin = anchorWorld - anchorScreen / zoom;
    applyTransform();
}

bool NodeGraphEditor::keyPressed (const juce::KeyPress& key)
{
    // Linux reports Ctrl+C as 'c', other systems as 'C'.
    const int code = juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) key.getKeyCode());

    if (! key.getModifiers().isAnyModifierKeyDown() && code == 'F')
    {
        fitToContent();
        return true;
    }

    if ((key.isKeyCode (juce::KeyPress::deleteKey) || key.isKeyCode (juce::KeyPress::backspaceKey))
        && ! key.getModifiers().isAnyModifierKeyDown() && canvas.hasSelection())
    {
        if (onRequestDeleteSelection)
            onRequestDeleteSelection (canvas.getSelectedNodeIds());
        return true;
    }

    if (key.getModifiers().isCommandDown() && code == 'C')
    {
        canvas.copySelectedToClipboard();
        return true;
    }

    if (key.getModifiers().isCommandDown() && ! key.getModifiers().isShiftDown() && code == 'X')
    {
        canvas.cutSelected();
        return true;
    }

    if (key.getModifiers().isCommandDown() && ! key.getModifiers().isShiftDown() && code == 'D')
    {
        canvas.duplicateSelected();
        return true;
    }

    if (key.getModifiers().isCommandDown() && ! key.getModifiers().isShiftDown() && code == 'A')
    {
        canvas.selectAll();
        return true;
    }

    if (key.isKeyCode (juce::KeyPress::escapeKey) && canvas.hasSelection())
    {
        canvas.clearSelection();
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

void NodeGraphEditor::showAddNodeMenu (juce::Point<float> screenPos, bool isForCable)
{
    if (! isForCable)
        canvas.forgetDroppedCable();
    const auto worldPos = screenToWorld (screenPos);

    // Nodes grouped by what they're for, each with a dot in the colour its
    // title bar will have. `types` keeps the menu order, so a result maps
    // straight back to a type.
    struct Group { const char* heading; std::vector<gallium::NodeType> types; };
    const std::vector<Group> groups {
        { "Sound",         { gallium::NodeType::oscillator, gallium::NodeType::sampler } },
        { "Effects",       { gallium::NodeType::filter, gallium::NodeType::shaper, gallium::NodeType::delay, gallium::NodeType::feedback } },
        { "Notes",         { gallium::NodeType::midiIn, gallium::NodeType::arpeggiator, gallium::NodeType::audioToMidi } },
        { "Modulation",    { gallium::NodeType::envelope, gallium::NodeType::random, gallium::NodeType::range } },
        { "Math & values", { gallium::NodeType::math, gallium::NodeType::constant } },
        { "In & out",      { gallium::NodeType::midiIn, gallium::NodeType::audioInput, gallium::NodeType::audioOutput } },
        { "Display",       { gallium::NodeType::visualizer, gallium::NodeType::comment } },
    };

    // One sub-menu per group, the group's dot beside its name (the colour
    // of its nodes' title bars, taken from its first node).
    std::vector<gallium::NodeType> types;
    juce::PopupMenu menu;
    const auto addGroup = [&menu] (const juce::String& heading, juce::PopupMenu sub, juce::Colour colour)
    {
        juce::PopupMenu::Item item (heading);
        item.subMenu = std::make_unique<juce::PopupMenu> (std::move (sub));
        item.image = menuDot (colour);
        menu.addItem (std::move (item));
    };
    const auto nodeItem = [this, &types] (juce::PopupMenu& sub, gallium::NodeType type)
    {
        types.push_back (type);
        const bool enabled = canvas.canAddNode (type);
        auto label = gallium::nodeTypeToString (type);
        if (! enabled)
            label += canvas.isShowingSubgraph() ? " (top-level graph only)" : " (only one allowed)";
        sub.addItem (juce::PopupMenu::Item (label)
                         .setID ((int) types.size())
                         .setEnabled (enabled)
                         .setImage (menuDot (gallium::skin::get().categoryColourFor (gallium::nodeTypeToString (type)))));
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
    static constexpr int newGraphItem = 1000, fromFileItem = 1001, savedGraphBase = 2000, voiceBoxItem = 3000, // static: usable inside the async callback below without capturing (MSVC is picky about that)
                         effectAtBase = 4000, effectChainBase = 5000;
    std::vector<juce::String> savedIds;

    juce::PopupMenu subgraphs;
    nodeItem (subgraphs, gallium::NodeType::graphInput);
    nodeItem (subgraphs, gallium::NodeType::graphOutput);
    subgraphs.addSeparator();
    subgraphs.addItem (newGraphItem, "New graph...");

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
    subgraphs.addSubMenu ("Existing graph", existing, ! savedIds.empty());
    subgraphs.addItem (fromFileItem, "From file...");

    // The built-in effects, by category: once placed where you clicked,
    // once (main graph only) put straight into the chain before Audio Out.
    const auto effectsMenu = [] (int base)
    {
        juce::PopupMenu m;
        const auto& list = gallium::effects::builtIn();
        for (auto& category : gallium::effects::categories())
        {
            m.addSectionHeader (category);
            for (size_t i = 0; i < list.size(); ++i)
                if (list[i].category == category)
                    m.addItem (base + (int) i, list[i].name);
        }
        return m;
    };
    subgraphs.addSubMenu ("Built-in effects", effectsMenu (effectAtBase), ! gallium::effects::builtIn().empty());
    addGroup ("Subgraphs", std::move (subgraphs), gallium::skin::get().categories.subgraph);

    if (! canvas.isShowingSubgraph() && ! isForCable)
    {
        menu.addSeparator();
        juce::PopupMenu::Item item ("Add effect before output");
        item.subMenu = std::make_unique<juce::PopupMenu> (effectsMenu (effectChainBase));
        item.image = menuDot (gallium::skin::get().categories.subgraph);
        menu.addItem (std::move (item));
    }

    // A voice box (around the selected nodes, if any).
    if (! isForCable)
    {
        menu.addSeparator();
        menu.addItem (juce::PopupMenu::Item (canvas.hasSelection() ? "Voice Box around the selection" : "Voice Box")
                          .setID (voiceBoxItem)
                          .setImage (menuDot (NodeGraphCanvas::voiceBoxColour())));
    }

    const auto globalPos = localPointToGlobal (screenPos.roundToInt());

    // SafePointer guards against the editor window closing while the async
    // menu is still open -- the callback can fire well after this function
    // returns, so `this` (and therefore `canvas`) might not exist anymore.
    menu.showMenuAsync (
        gallium::editor::menuAt (*this, globalPos),
        [safeThis = juce::Component::SafePointer<NodeGraphEditor> (this), types, worldPos, savedIds] (int result)
        {
            if (safeThis == nullptr)
                return;
            if (result <= 0)
                return safeThis->canvas.forgetDroppedCable();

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

            const int numEffects = (int) gallium::effects::builtIn().size();
            if (result >= effectAtBase && result < effectAtBase + numEffects)
            {
                if (safeThis->onRequestAddEffectAt)
                    safeThis->onRequestAddEffectAt (result - effectAtBase, worldPos);
                return;
            }
            if (result >= effectChainBase && result < effectChainBase + numEffects)
            {
                if (safeThis->onRequestAddEffectToChain)
                    safeThis->onRequestAddEffectToChain (result - effectChainBase);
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
    canvas.setViewZoom (currentZoom);
    canvas.repaint();
    zoomControls.percent.setButtonText (juce::String (juce::roundToInt (currentZoom * 100.0f)) + "%");
}

} // namespace gallium::editor
