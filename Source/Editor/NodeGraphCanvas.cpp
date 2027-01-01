#include "NodeGraphCanvas.h"
#include "MenuPlacement.h"
#include "NoteBox.h"
#include "../Nodes/ArpeggiatorNode.h"
#include "../Nodes/AudioToMidiNode.h"
#include "../Nodes/MathNode.h"
#include "../Nodes/MidiInNode.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/SamplerNode.h"
#include "../Nodes/SubgraphNode.h"
#include "Skin.h"
#include "Settings.h"
#include "NodeComponentFactory.h"
#include "CommentNodeComponent.h"
#include "../Nodes/AudioOutputNode.h"
#include "../Graph/Arrange.h"
#include "../Graph/GraphState.h"
#include "../Graph/GraphText.h"
#include "../Graph/Project.h"
#include "../Graph/Recordings.h"
#include "../Graph/Sounds.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <unordered_map>

namespace gallium::editor
{

// Voice boxes -- the handle that takes the mouse (the rest is at the end of this file).
namespace
{
    constexpr float boxHeaderHeight = 32.0f;
    constexpr float boxCorner = 18.0f;
    const int voiceChoices[] = { 1, 2, 4, 6, 8, 12, 16, 24, 32, 48, 64 };

    juce::Rectangle<float> voicesLabelArea (juce::Rectangle<float> box)
    {
        return box.withHeight (boxHeaderHeight).removeFromRight (190.0f);
    }
}

/** The part of a voice box that takes the mouse: its header (drag to move
    it and the nodes in it; click the voice count or right-click for the
    menu) and its bottom-right corner (drag to resize). The rest lets
    clicks through to the canvas, and the box itself is drawn by the canvas
    (drawVoiceBoxes()), under the cables. */
class NodeGraphCanvas::VoiceBoxHandle : public juce::Component
{
public:
    VoiceBoxHandle (NodeGraphCanvas& c, juce::String boxId) : canvas (c), id (std::move (boxId)) {}

    const juce::String& getBoxId() const noexcept { return id; }

    bool hitTest (int x, int y) override
    {
        return (float) y < boxHeaderHeight
            || ((float) x > (float) getWidth() - boxCorner && (float) y > (float) getHeight() - boxCorner);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor ((float) e.y > boxHeaderHeight ? juce::MouseCursor::BottomRightCornerResizeCursor
                                                      : juce::MouseCursor::DraggingHandCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto* box = canvas.findVoiceBox (id);
        if (box == nullptr)
            return;

        const auto local = voicesLabelArea (box->bounds.withPosition (0.0f, 0.0f));
        if (e.mods.isPopupMenu() || local.contains (e.position))
        {
            showMenu (*box);
            return;
        }

        resizing = e.position.y > boxHeaderHeight;
        startBounds = box->bounds;
        moving.clear();
        startPositions.clear();
        if (! resizing)
            for (auto& n : canvas.graph.getNodes())
                if (box->bounds.contains (n->editorPosition + juce::Point<float> (1.0f, 1.0f)))
                {
                    moving.push_back (n.get());
                    startPositions.push_back (n->editorPosition);
                }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto* box = canvas.findVoiceBox (id);
        if (box == nullptr || startBounds.isEmpty())
            return;

        const auto delta = e.getOffsetFromDragStart().toFloat();
        if (resizing)
        {
            box->bounds = startBounds.withSize (juce::jmax (260.0f, startBounds.getWidth() + delta.x),
                                                juce::jmax (160.0f, startBounds.getHeight() + delta.y));
        }
        else
        {
            box->bounds = startBounds + delta;
            for (size_t i = 0; i < moving.size(); ++i)
            {
                moving[i]->editorPosition = startPositions[i] + delta;
                if (auto* comp = canvas.findComponentFor (moving[i]))
                    comp->setTopLeftPosition (moving[i]->editorPosition.roundToInt());
            }
        }

        setBounds (box->bounds.getSmallestIntegerContainer());
        canvas.repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (! startBounds.isEmpty())
            canvas.voiceBoxEdited();
        startBounds = {};
    }

private:
    void showMenu (gallium::NodeGraph::VoiceBox& box)
    {
        juce::PopupMenu voices;
        for (int n : voiceChoices)
            voices.addItem (n, juce::String (n) + (n == 1 ? " voice (one note at a time)" : " voices"), true, box.voices == n);

        juce::PopupMenu menu;
        menu.addSectionHeader ("Nodes in this box play once per note");
        menu.addSubMenu ("Voices", voices);
        menu.addItem (1001, "A repeated note gets a new voice", box.voices > 1, box.restrike);
        menu.addSeparator();
        menu.addItem (1000, "Delete voice box (keeps its nodes)");

        // At the mouse, at the interface size: the canvas is zoomed by a
        // transform, which throws off placing a menu against this component.
        menu.showMenuAsync (gallium::editor::menuAtMouse (canvas),
            [safe = juce::Component::SafePointer<NodeGraphCanvas> (&canvas), boxId = id] (int result)
            {
                if (safe == nullptr || result <= 0)
                    return;

                auto& boxes = safe->graph.voiceBoxes;
                if (result == 1000)
                {
                    boxes.erase (std::remove_if (boxes.begin(), boxes.end(),
                                                 [&] (const gallium::NodeGraph::VoiceBox& b) { return b.id == boxId; }),
                                 boxes.end());
                    safe->refreshFromGraph();
                    safe->voiceBoxEdited();
                    return;
                }

                if (auto* b = safe->findVoiceBox (boxId))
                {
                    if (result == 1001)
                        b->restrike = ! b->restrike;
                    else
                        b->voices = result;
                    safe->voiceBoxEdited();
                }
            });
    }

    NodeGraphCanvas& canvas;
    const juce::String id;
    bool resizing = false;
    juce::Rectangle<float> startBounds;
    std::vector<gallium::Node*> moving;
    std::vector<juce::Point<float>> startPositions;
};

NodeGraphCanvas::~NodeGraphCanvas()
{
    --gallium::OutputPort::watchers;
}


NodeGraphCanvas::NodeGraphCanvas (gallium::NodeGraph& graphToDisplay, std::function<void()> onGraphChangedCallback,
                                  NodeComponentContext context, bool isSubgraphView)
    : graph (graphToDisplay), onGraphChanged (std::move (onGraphChangedCallback)),
      componentContext (std::move (context)), subgraphView (isSubgraphView)
{
    ++gallium::OutputPort::watchers;   // the cables show what's running through them

    // Let clicks/drags/scrolls on empty background fall through to the
    // pan/zoom viewport (our parent); nodes remain independently clickable
    // since they opt back in individually.
    setInterceptsMouseClicks (false, true);

    linkController.onTargetsChanged = [this]
    {
        for (auto& comp : nodeComponents)
            comp->repaint(); // the inputs that could take the macro light up
    };
    linkController.getMacros = [this]
    {
        std::vector<gallium::Macro*> macros;
        for (auto& m : graph.getMacros())
            macros.push_back (m.get());
        return macros;
    };
    linkController.getMovers = [this] (const gallium::InputPort& port)
    {
        const auto [node, input] = findInput (port);
        return node != nullptr ? gallium::modulation::sourcesFor (graph, *node, input) : std::vector<gallium::modulation::Source>();
    };
    linkController.connectMover = [this] (const gallium::InputPort& port, const gallium::modulation::Source& source, const gallium::modulation::Travel& travel)
    {
        if (const auto [node, input] = findInput (port); node != nullptr)
            move (*node, input, source.nodeId, source.output, travel);
    };
    linkController.addMover = [this] (const gallium::InputPort& port, gallium::modulation::Kind kind, const gallium::modulation::Travel& travel)
    {
        const bool sawAll = isAllInView && isAllInView();
        if (const auto [node, input] = findInput (port); node != nullptr)
            showAdded (gallium::modulation::add (graph, kind, *node, input, travel), *node, sawAll);
    };
    linkController.whatMoves = [this] (const gallium::InputPort& port)
    {
        const auto [node, input] = findInput (port);
        return node != nullptr ? gallium::modulation::whatMoves (*node, input) : juce::String();
    };
    linkController.canMove = [this] (const gallium::InputPort& port)
    {
        const auto [node, input] = findInput (port);
        return node != nullptr && gallium::modulation::canMove (*node, input);
    };
    linkController.disconnect = [this] (const gallium::InputPort& port)
    {
        const auto [node, input] = findInput (port);
        if (node == nullptr)
            return;
        graph.disconnect (node->id, input);
        if (onGraphChanged)
            onGraphChanged();
        repaint();
    };
    linkController.takeKeys = [this]
    {
        if (auto* editor = getParentComponent()) // it's what handles them
            editor->grabKeyboardFocus();
    };

    refreshFromGraph();
    startTimerHz (30); // cable activity -- see timerCallback()
}

namespace
{
    /** Scrolling moves the canvas wherever the pointer is: a slider that
        happens to be under it mustn't turn. */
    void letWheelThrough (juce::Component& c)
    {
        if (auto* slider = dynamic_cast<juce::Slider*> (&c))
            slider->setScrollWheelEnabled (false);
        for (auto* child : c.getChildren())
            letWheelThrough (*child);
    }
}

void NodeGraphCanvas::findMissingIn (const juce::File& folder)
{
    const auto fileFor = [&folder] (const juce::String& name, bool inPack) { return folder.getChildFile (gallium::sounds::Reference::fromString (name, inPack).getFileName()); };
    bool found = false;
    for (const auto& n : graph.getNodes())
        if (auto* sampler = dynamic_cast<gallium::SamplerNode*> (n.get()); sampler != nullptr && sampler->isMissing() && ! sampler->isUnplayable() && sampler->getSoundName().isNotEmpty())
            found = sampler->loadFile (fileFor (sampler->getSoundName(), sampler->isSoundInPack())) || found;
        else if (auto* osc = dynamic_cast<gallium::OscillatorNode*> (n.get()); osc != nullptr && osc->isTableMissing())
            found = osc->loadTable (fileFor (osc->getTableName(), osc->isTableInPack())) || found;
    if (found)
        graphChangedByNode();
}

void NodeGraphCanvas::refreshFromGraph()
{
    // A wholesale rebuild may have replaced node objects (a Subgraph node
    // whose sockets changed is swapped for a new object under the same id
    // -- see SubgraphNode::syncInterface()), so drop any selected/pending
    // pointer that no longer belongs to this graph before it can dangle.
    const auto stillInGraph = [this] (gallium::Node* n)
    {
        for (auto& live : graph.getNodes())
            if (live.get() == n)
                return true;
        return false;
    };
    selectedNodes.erase (std::remove_if (selectedNodes.begin(), selectedNodes.end(),
                                         [&] (gallium::Node* n) { return ! stillInGraph (n); }),
                         selectedNodes.end());
    marqueeBaseSelection.clear();
    groupDragStartPositions.clear();
    pending.active = false; // an undo in the middle of dragging a cable: what it was dragged from is drawn afresh below
    knobHighlight.setVisible (false);

    nodeComponents.clear();
    refreshVoiceBoxHandles(); // first, so they sit behind the nodes

    for (auto& n : graph.getNodes())
    {
        auto comp = createNodeComponent (*n, linkController, componentContext);
        comp->setTopLeftPosition ((int) n->editorPosition.x, (int) n->editorPosition.y);
        comp->setListener (this);
        comp->setMacroLinkController (linkController);
        comp->setOverview (isOverview(), viewZoom);
        letWheelThrough (*comp);
        comp->setUpDoubleClicks();
        comp->setAlpha (n->idle ? idleAlpha : 1.0f);
        addAndMakeVisible (*comp);
        nodeComponents.push_back (std::move (comp));
    }

    syncSelectionVisuals();

    // Belt-and-suspenders: don't rely on whatever incidental repainting
    // JUCE does as a side effect of adding/removing children to correctly
    // show every cable after a wholesale rebuild (e.g. a text-mode save) --
    // just repaint the whole canvas outright.
    repaint();
}

bool NodeGraphCanvas::canAddNode (gallium::NodeType type) const
{
    if (type == gallium::NodeType::subgraph)
        return false;

    if (type != gallium::NodeType::audioOutput)
        return true;

    if (subgraphView)
        return false;

    for (auto& n : graph.getNodes())
        if (dynamic_cast<gallium::AudioOutputNode*> (n.get()) != nullptr)
            return false;

    return true;
}

void NodeGraphCanvas::addNodeAt (gallium::NodeType type, juce::Point<float> worldPos)
{
    if (! canAddNode (type))
        return;

    auto id = graph.generateUniqueId (gallium::nodeTypeToString (type).toLowerCase().replaceCharacter (' ', '-'));
    auto node = gallium::createNode (type, id);
    if (node == nullptr)
        return;

    const bool hadArpeggiator = hasArpeggiator();
    node->editorPosition = worldPos;
    graph.addNode (node);

    // A node that plays notes, added to a patch with one MIDI In: plug it
    // in, so it plays straight away. With several, it's left for you to
    // choose (click its MIDI socket), rather than guessing which.
    // An Arpeggiator goes in front of everything that MIDI In plays, or
    // there'd be nothing to hear it on. If there's one already, this is for
    // another part, and what that plays is left for you to choose too.
    if (auto* midiIn = soleMidiIn())
    {
        const bool isArpeggiator = type == gallium::NodeType::arpeggiator;
        if (isArpeggiator && ! hadArpeggiator)
            graph.insertArpeggiator (node->id, midiIn->id);
        else if (isArpeggiator || ! hadArpeggiator)
            for (int i = 0; i < (int) node->inputs.size(); ++i)
                if (node->inputs[(size_t) i]->acceptsMidi)
                {
                    graph.connect (midiIn->id, 0, node->id, i);
                    break;
                }
    }
    plugIn (*node);

    refreshFromGraph();

    if (onGraphChanged)
        onGraphChanged();

    // A new comment is ready to type in (unless it's zoomed out to a block).
    if (type == gallium::NodeType::comment && ! isOverview())
        for (auto& c : nodeComponents)
            if (auto* comment = dynamic_cast<CommentNodeComponent*> (c.get()); comment != nullptr && &c->getNode() == node.get())
                comment->startTyping();
}

void NodeGraphCanvas::plugIn (gallium::Node& fresh)
{
    const auto cable = std::exchange (dropped, std::nullopt);
    auto* other = cable.has_value() ? graph.findNode (cable->nodeId) : nullptr;
    if (other == nullptr || cable->port >= (int) (cable->isOutput ? other->outputs.size() : other->inputs.size()))
        return;

    // Its socket goes where the cable was let go.
    const auto size = gallium::roughBounds (fresh);
    fresh.editorPosition -= juce::Point<float> (cable->isOutput ? 0.0f : size.getWidth(), 46.0f);

    if (! cable->isOutput)
    {
        // The first output that fits, or both sides at once if it has them.
        const auto& in = *other->inputs[(size_t) cable->port];
        int best = -1;
        for (int i = 0; i < (int) fresh.outputs.size(); ++i)
            if (gallium::NodeGraph::canConnect (*fresh.outputs[(size_t) i], in) && (best < 0 || fresh.outputs[(size_t) i]->name == "Stereo"))
                best = i;
        if (best >= 0)
            graph.connect (fresh.id, best, other->id, cable->port);
        return;
    }

    // The first socket that's there for a signal, and the other side's if it's one of two.
    const auto& out = *other->outputs[(size_t) cable->port];
    const bool isMidi = out.kind.load() == gallium::SignalKind::midi, isMath = dynamic_cast<const gallium::MathNode*> (&fresh) != nullptr;
    for (int i = 0; i < (int) fresh.inputs.size(); ++i)
    {
        const auto& in = *fresh.inputs[(size_t) i];
        if (in.recorded || in.acceptsMidi != isMidi || ! (isMidi || in.signalOnly || isMath))
            continue;
        graph.connect (other->id, cable->port, fresh.id, i);
        if (in.name == "Left" && i + 1 < (int) fresh.inputs.size() && fresh.inputs[(size_t) i + 1]->name == "Right")
            graph.connect (other->id, cable->port, fresh.id, i + 1);
        break;
    }
}

gallium::Node* NodeGraphCanvas::soleMidiIn() const
{
    gallium::Node* found = nullptr;
    for (auto& n : graph.getNodes())
        if (dynamic_cast<const gallium::MidiInNode*> (n.get()) != nullptr)
        {
            if (found != nullptr)
                return nullptr; // more than one
            found = n.get();
        }
    return found;
}

bool NodeGraphCanvas::hasArpeggiator() const
{
    for (auto& n : graph.getNodes())
        if (dynamic_cast<const gallium::ArpeggiatorNode*> (n.get()) != nullptr)
            return true;
    return false;
}

void NodeGraphCanvas::midiSocketClicked (NodeComponent& source, int inputPortIndex)
{
    auto* target = &source.getNode();
    if (! juce::isPositiveAndBelow (inputPortIndex, (int) target->inputs.size()))
        return;

    // Every MIDI In in this graph, described by what it listens to, and
    // every Arpeggiator and Audio to MIDI that isn't itself played by this
    // node.
    const auto isPlayedByTarget = [target] (const gallium::Node* n)
    {
        for (int i = 0; n != nullptr && i < 64; ++i)
        {
            if (n == target)
                return true;
            const auto* arp = dynamic_cast<const gallium::ArpeggiatorNode*> (n);
            n = arp != nullptr ? arp->midiInput.sourceNode.load() : nullptr;
        }
        return false;
    };
    const auto listensToTarget = [target] (const gallium::Node* listener)
    {
        // Through anything on the way there: that would be a loop.
        std::vector<const gallium::Node*> seen { listener };
        for (size_t i = 0; i < seen.size(); ++i)
        {
            if (seen[i] == target)
                return true;
            for (auto& in : seen[i]->inputs)
                if (in->mode.load() == gallium::InputSourceMode::connection)
                    if (const auto* from = in->sourceNode.load(); from != nullptr && std::find (seen.begin(), seen.end(), from) == seen.end())
                        seen.push_back (from);
        }
        return false;
    };
    juce::PopupMenu menu;
    std::vector<gallium::Node*> midiIns;
    for (auto& n : graph.getNodes())
        if (dynamic_cast<const gallium::MidiInNode*> (n.get()) != nullptr
            || (dynamic_cast<const gallium::ArpeggiatorNode*> (n.get()) != nullptr && ! isPlayedByTarget (n.get()))
            || (dynamic_cast<const gallium::AudioToMidiNode*> (n.get()) != nullptr && ! listensToTarget (n.get())))
        {
            midiIns.push_back (n.get());
            menu.addItem ((int) midiIns.size(), "Connect to " + describeNoteSource (*n));
        }
    if (! midiIns.empty())
        menu.addSeparator();
    menu.addItem (1000, midiIns.empty() ? "Add a MIDI In and connect it" : "Add another MIDI In and connect it");

    const auto targetId = target->id;
    menu.showMenuAsync (gallium::editor::menuAtMouse (*this),
        [safeThis = juce::Component::SafePointer<NodeGraphCanvas> (this), targetId, inputPortIndex, midiIns] (int result)
        {
            if (safeThis == nullptr || result == 0)
                return;
            auto& self = *safeThis;
            auto* dst = self.graph.findNode (targetId);
            if (dst == nullptr)
                return;

            juce::String sourceId;
            if (result == 1000)
            {
                // A new MIDI In just to the left of the node, level with the socket.
                sourceId = self.graph.generateUniqueId ("midi-in");
                auto midiIn = gallium::createNode (gallium::NodeType::midiIn, sourceId);
                midiIn->editorPosition = dst->editorPosition - juce::Point<float> (250.0f, 0.0f);
                self.graph.addNode (midiIn);
            }
            else if (juce::isPositiveAndBelow (result - 1, (int) midiIns.size()))
            {
                // Still there? (The menu was open while anything could happen.)
                for (auto& n : self.graph.getNodes())
                    if (n.get() == midiIns[(size_t) (result - 1)])
                        sourceId = n->id;
            }

            if (sourceId.isNotEmpty() && self.graph.connect (sourceId, 0, targetId, inputPortIndex))
            {
                self.refreshFromGraph();
                if (self.onGraphChanged)
                    self.onGraphChanged();
            }
        });
}

juce::String NodeGraphCanvas::describeNoteSource (const gallium::Node& node)
{
    if (const auto* arp = dynamic_cast<const gallium::ArpeggiatorNode*> (&node))
        return arp->getShape() == gallium::ArpeggiatorNode::Shape::pattern
                 ? "Arpeggiator (" + juce::String (arp->getSteps()) + " steps)"
                 : "Arpeggiator (" + gallium::ArpeggiatorNode::shapeName (arp->getShape()).toLowerCase() + ")";

    const auto* midiIn = dynamic_cast<const gallium::MidiInNode*> (&node);
    if (midiIn == nullptr)
        return node.displayName;

    juce::StringArray parts;
    const int ch = midiIn->channel.load();
    parts.add (ch == 0 ? "all channels" : "channel " + juce::String (ch));
    const int lo = midiIn->lowNote.load(), hi = midiIn->highNote.load();
    if (lo > 0 || hi < 127)
        parts.add (noteName (lo) + " to " + noteName (hi));
    const int t = midiIn->transpose.load();
    if (t != 0)
        parts.add ((t > 0 ? "+" : "") + juce::String (t) + " semitones");
    return "MIDI In (" + parts.joinIntoString (", ") + ")";
}

void NodeGraphCanvas::addLinkedSubgraphAt (const juce::String& definitionId, juce::Point<float> worldPos)
{
    if (componentContext.project == nullptr)
        return;

    juce::String error;
    const auto added = componentContext.project->addLinkedNode (graph, definitionId, worldPos, error);
    if (added == nullptr)
    {
        if (onError)
            onError ("Couldn't add that graph", error);
        return;
    }
    plugIn (*added);

    refreshFromGraph();
    if (onGraphChanged)
        onGraphChanged();
}

void NodeGraphCanvas::addNewSubgraphAt (const juce::String& name, juce::Point<float> worldPos)
{
    if (componentContext.project == nullptr)
        return;

    juce::String error;
    const auto added = componentContext.project->addNewGraphNode (graph, name, worldPos, error);
    if (added == nullptr)
    {
        if (onError)
            onError ("Couldn't create the graph", error);
        return;
    }
    plugIn (*added);

    refreshFromGraph();
    if (onGraphChanged)
        onGraphChanged();
}

NodeComponent* NodeGraphCanvas::findComponentFor (gallium::Node* n) const
{
    for (auto& c : nodeComponents)
        if (&c->getNode() == n)
            return c.get();
    return nullptr;
}

void NodeGraphCanvas::paint (juce::Graphics& g)
{
    drawBackgroundGrid (g);
    drawVoiceBoxes (g);

    // Shadows under the nodes (which paint themselves on top), for the
    // ones near the area being repainted. Not in the zoomed-out overview,
    // where they'd be a pixel or two wide.
    const bool overview = viewZoom < overviewBelow;
    if (gallium::skin::get().shape.shadow > 0.0f && ! overview)
    {
        const auto clip = g.getClipBounds().toFloat().expanded (24.0f);
        const float corner = gallium::skin::get().shape.nodeCorner;
        for (auto& c : nodeComponents)
            if (c->isVisible() && clip.intersects (c->getBounds().toFloat()))
                gallium::skin::drawShadow (g, c->getBounds().toFloat(), corner, 14.0f, 1.0f, viewZoom < 0.75f ? 3 : 5);
    }

    // Every existing connection that crosses the area being repainted, lit
    // by the signal it carries (timerCallback()).
    const bool showActivity = gallium::settings::get().cableActivity != gallium::settings::CableActivity::off;
    const auto cableClip = g.getClipBounds().toFloat();
    forEachCable ([&] (juce::Point<float> from, juce::Point<float> to, const gallium::InputPort& in, const gallium::OutputPort& out)
    {
        if (! cableClip.intersects (roughCableBounds (from, to)))
            return;
        if (in.recorded)
        {
            drawRecordingCable (g, from, to);
            return;
        }

        static const CableState silent;
        static const CableState silentMidi { 0.0f, 0.0f, false, true };
        const bool midi = out.kind.load() == gallium::SignalKind::midi;
        const CableState* state = nullptr;
        if (showActivity)
        {
            const auto it = cableStates.find (&in);
            state = it != cableStates.end() ? &it->second : (midi ? &silentMidi : &silent);
        }
        const auto& colours = gallium::skin::get().colours;
        drawCable (g, from, to, midi ? colours.cableMidi : colours.cable, state);
    });

    // The cable currently being dragged, if any, or just dropped.
    if (pending.active || dropped.has_value())
    {
        if (auto* anchorComp = findComponentFor (pending.anchorNode))
        {
            const auto from = pending.anchorIsOutput
                                   ? anchorComp->getPosition().toFloat() + anchorComp->getOutputPortCenter (pending.anchorPortIndex)
                                   : anchorComp->getPosition().toFloat() + anchorComp->getInputPortCenter (pending.anchorPortIndex);
            const auto& colours = gallium::skin::get().colours;
            drawCable (g, from, pending.currentPos, pendingKind() == NodeComponent::DragKind::midi ? colours.cableMidi : colours.cableActive);
        }
    }
}

void NodeGraphCanvas::drawBackgroundGrid (juce::Graphics& g) const
{
    // Only draw dots within the region that's actually visible/dirty --
    // g.getClipBounds() is already in this component's local (world) space,
    // so this naturally stays cheap regardless of how far the view has
    // panned.
    //
    // Zoomed out, the grid gets coarser instead of denser: the spacing
    // doubles until it's at least minScreenSpacing on screen. Otherwise a
    // 15% view draws twenty thousand sub-pixel dots on every repaint, which
    // was most of the cost of a zoomed-out canvas. Dots and lines don't get
    // thinner than half their size at 100%, so the grid keeps its look.
    constexpr int baseSpacing = 32;
    constexpr float minScreenSpacing = 16.0f;
    const float zoom = juce::jmax (0.01f, viewZoom);
    int spacing = baseSpacing;
    while ((float) spacing * zoom < minScreenSpacing && spacing < (1 << 20))
        spacing *= 2;
    const float grow = juce::jmax (1.0f, 0.5f / zoom); // world units per unit of size at 100%, at least

    // A dot a couple of pixels across looks the same drawn as a square, and
    // a square is much quicker to draw.
    const auto dot = [&g, zoom] (float x, float y, float d)
    {
        if (d * zoom < 2.5f)
            g.fillRect (x, y, d, d);
        else
            g.fillEllipse (x, y, d, d);
    };

    if (viewZoom < gridFrom)
        return;

    const auto clip = g.getClipBounds();
    const int startX = (clip.getX() / spacing - 1) * spacing;
    const int startY = (clip.getY() / spacing - 1) * spacing;

    const auto& skin = gallium::skin::get();
    const int majorEvery = juce::roundToInt (skin.shape.gridMajorEvery);
    auto isMajor = [majorEvery, spacing] (int v) { return majorEvery > 0 && juce::negativeAwareModulo (v / spacing, majorEvery) == 0; };
    const float size = skin.shape.gridDot * grow;

    switch (skin.style.grid)
    {
        case gallium::skin::GridStyle::none:
            break;

        case gallium::skin::GridStyle::lines:
            for (int x = startX; x <= clip.getRight() + spacing; x += spacing)
            {
                g.setColour (isMajor (x) ? skin.colours.gridMajor : skin.colours.grid);
                g.fillRect ((float) x - size * 0.25f, (float) clip.getY(), size * 0.5f, (float) clip.getHeight());
            }
            for (int y = startY; y <= clip.getBottom() + spacing; y += spacing)
            {
                g.setColour (isMajor (y) ? skin.colours.gridMajor : skin.colours.grid);
                g.fillRect ((float) clip.getX(), (float) y - size * 0.25f, (float) clip.getWidth(), size * 0.5f);
            }
            break;

        case gallium::skin::GridStyle::crosses:
            for (int x = startX; x <= clip.getRight() + spacing; x += spacing)
                for (int y = startY; y <= clip.getBottom() + spacing; y += spacing)
                {
                    const bool major = isMajor (x) && isMajor (y);
                    const float arm = (major ? 4.5f : 3.0f) * juce::jmax (grow, size * 0.6f);
                    const float w = juce::jmax (grow, size * 0.5f);
                    g.setColour (major ? skin.colours.gridMajor : skin.colours.grid);
                    g.fillRect ((float) x - arm, (float) y - w * 0.5f, arm * 2.0f, w);
                    g.fillRect ((float) x - w * 0.5f, (float) y - arm, w, arm * 2.0f);
                }
            break;

        case gallium::skin::GridStyle::graph:
        {
            // Graph paper: faint lines every quarter square, the main lines, and the major ones.
            const int fine = spacing / 4;
            const float w = juce::jmax (0.5f * grow, size * 0.5f);
            g.setColour (skin.colours.grid.withMultipliedAlpha (0.45f));
            for (int x = startX; x <= clip.getRight() + spacing; x += fine)
                if (x % spacing != 0)
                    g.fillRect ((float) x - 0.25f * grow, (float) clip.getY(), 0.5f * grow, (float) clip.getHeight());
            for (int y = startY; y <= clip.getBottom() + spacing; y += fine)
                if (y % spacing != 0)
                    g.fillRect ((float) clip.getX(), (float) y - 0.25f * grow, (float) clip.getWidth(), 0.5f * grow);
            for (int x = startX; x <= clip.getRight() + spacing; x += spacing)
            {
                g.setColour (isMajor (x) ? skin.colours.gridMajor : skin.colours.grid);
                g.fillRect ((float) x - w * 0.5f, (float) clip.getY(), w, (float) clip.getHeight());
            }
            for (int y = startY; y <= clip.getBottom() + spacing; y += spacing)
            {
                g.setColour (isMajor (y) ? skin.colours.gridMajor : skin.colours.grid);
                g.fillRect ((float) clip.getX(), (float) y - w * 0.5f, (float) clip.getWidth(), w);
            }
            break;
        }

        case gallium::skin::GridStyle::diagonal:
        {
            // Lines at 45 degrees, `spacing` apart, anchored to the world so they don't drift:
            // line c runs through every (c + y, y). Only the ones crossing the clip are drawn.
            const float w = juce::jmax (0.6f * grow, size * 0.5f);
            const float y0 = (float) clip.getY() - (float) spacing, y1 = (float) clip.getBottom() + (float) spacing;
            const int firstC = (int) std::floor ((float) (clip.getX() - clip.getBottom()) / (float) spacing - 1.0f) * spacing;
            const int lastC = clip.getRight() - clip.getY() + spacing;
            for (int c = firstC; c <= lastC; c += spacing)
            {
                g.setColour (isMajor (c) ? skin.colours.gridMajor : skin.colours.grid);
                g.drawLine ((float) c + y0, y0, (float) c + y1, y1, w);
            }
            break;
        }

        case gallium::skin::GridStyle::staggered:
        {
            // A triangular lattice: rows closer together, every other one shifted by half a step.
            const int rowStep = juce::roundToInt ((float) spacing * 0.866f);
            const int firstRow = clip.getY() / rowStep - 1;
            for (int row = firstRow; row * rowStep <= clip.getBottom() + spacing; ++row)
            {
                const int y = row * rowStep;
                const int shift = (row & 1) != 0 ? spacing / 2 : 0;
                for (int x = startX + shift; x <= clip.getRight() + spacing; x += spacing)
                {
                    const bool major = majorEvery > 0 && juce::negativeAwareModulo (row, majorEvery) == 0 && isMajor (x - shift);
                    const float d = major ? size * 1.3f : size;
                    g.setColour (major ? skin.colours.gridMajor : skin.colours.grid);
                    dot ((float) x - d * 0.5f, (float) y - d * 0.5f, d);
                }
            }
            break;
        }

        case gallium::skin::GridStyle::dots:
        default:
            for (int x = startX; x <= clip.getRight() + spacing; x += spacing)
                for (int y = startY; y <= clip.getBottom() + spacing; y += spacing)
                {
                    const bool major = isMajor (x) && isMajor (y);
                    const float d = major ? size * 1.25f : size;
                    g.setColour (major ? skin.colours.gridMajor : skin.colours.grid);
                    dot ((float) x + (size - d) * 0.5f, (float) y + (size - d) * 0.5f, d);
                }
            break;
    }
}

juce::Rectangle<float> NodeGraphCanvas::roughCableBounds (juce::Point<float> from, juce::Point<float> to)
{
    // Somewhere inside this, whatever the cable style -- a curve's bend, a
    // sagging cable's droop, a stepped one's detour -- plus room for its
    // glow. Cheap enough to test every cable against every repaint, which
    // building each one's path isn't.
    const float bend = juce::jmax (30.0f, std::abs (to.x - from.x) * 0.5f);
    const float droop = 18.0f + from.getDistanceFrom (to) * 0.22f;
    return juce::Rectangle<float> (from, to).expanded (bend + 24.0f, droop + 24.0f);
}

juce::Path NodeGraphCanvas::cablePath (juce::Point<float> from, juce::Point<float> to)
{
    juce::Path path;
    path.startNewSubPath (from);

    switch (gallium::skin::get().style.cables)
    {
        case gallium::skin::CableStyle::straight:
            path.lineTo (to);
            return path;

        case gallium::skin::CableStyle::stepped:
        {
            // Across, down or up, across, with rounded corners. A cable going
            // backwards steps out and back round instead.
            juce::Path corners;
            corners.startNewSubPath (from);
            if (to.x >= from.x + 24.0f)
            {
                const float midX = (from.x + to.x) * 0.5f;
                corners.lineTo (midX, from.y);
                corners.lineTo (midX, to.y);
            }
            else
            {
                const float midY = (from.y + to.y) * 0.5f;
                corners.lineTo (from.x + 16.0f, from.y);
                corners.lineTo (from.x + 16.0f, midY);
                corners.lineTo (to.x - 16.0f, midY);
                corners.lineTo (to.x - 16.0f, to.y);
            }
            corners.lineTo (to);
            return corners.createPathWithRoundedCorners (10.0f);
        }

        case gallium::skin::CableStyle::angled:
        {
            // Out, across on a slant, and in, like a trace on a circuit board.
            const float lead = juce::jlimit (12.0f, 40.0f, std::abs (to.x - from.x) * 0.2f);
            juce::Path corners;
            corners.startNewSubPath (from);
            corners.lineTo (from.x + lead, from.y);
            corners.lineTo (to.x - lead, to.y);
            corners.lineTo (to);
            return corners.createPathWithRoundedCorners (6.0f);
        }

        case gallium::skin::CableStyle::sag:
        {
            // Hanging under its own weight: the longer the cable, the lower it droops.
            const float span = from.getDistanceFrom (to);
            const float droop = 18.0f + span * 0.22f;
            const float lowY = juce::jmax (from.y, to.y) + droop;
            path.cubicTo (from.x + (to.x - from.x) * 0.25f, lowY, from.x + (to.x - from.x) * 0.75f, lowY, to.x, to.y);
            return path;
        }

        case gallium::skin::CableStyle::curve:
        default:
            break;
    }

    const float bend = juce::jmax (30.0f, std::abs (to.x - from.x) * 0.5f);
    path.cubicTo (from.x + bend, from.y, to.x - bend, to.y, to.x, to.y);
    return path;
}

void NodeGraphCanvas::forEachCable (const std::function<void (juce::Point<float>, juce::Point<float>,
                                                               const gallium::InputPort&, const gallium::OutputPort&)>& fn) const
{
    // Read straight from live InputPort state.
    for (auto& n : graph.getNodes())
    {
        auto* dstComp = findComponentFor (n.get());
        if (dstComp == nullptr)
            continue;

        for (int i = 0; i < (int) n->inputs.size(); ++i)
        {
            auto& in = *n->inputs[(size_t) i];
            if (in.mode.load() != gallium::InputSourceMode::connection)
                continue;

            auto* src = in.sourceNode.load();
            if (src == nullptr)
                continue;

            auto* srcComp = findComponentFor (src);
            if (srcComp == nullptr)
                continue;

            const int outIdx = in.sourceOutputIndex.load();
            if (! juce::isPositiveAndBelow (outIdx, (int) src->outputs.size()))
                continue;

            fn (srcComp->getPosition().toFloat() + srcComp->getOutputPortCenter (outIdx),
                dstComp->getPosition().toFloat() + dstComp->getInputPortCenter (i),
                in, *src->outputs[(size_t) outIdx]);
        }
    }
}

namespace
{
    constexpr float flowSpacing = 22.0f;  // px between the dots that travel along a lit cable

    /** How brightly a cable carrying this peak level is lit: 0 below -80 dB, rising to 1 at 0 dB. */
    float intensityForLevel (float peak)
    {
        if (! (peak > 1.0e-4f))
            return 0.0f;
        return juce::jlimit (0.0f, 1.0f, 0.25f + 0.75f * (20.0f * std::log10 (peak) + 60.0f) / 60.0f);
    }

    /** How brightly a cable is lit: by loudness for sound, and a steady
        middle brightness for a value (a frequency of 440 isn't "loud"). */
    float intensityFor (float peak, bool isValue)
    {
        if (isValue)
            return peak > 1.0e-4f ? 0.6f : 0.0f;
        return intensityForLevel (peak);
    }

    /** The meter colour for a peak level, like a level meter's: the skin's
        lit colour up to -24 dB, warming to cableLoud at 0 dB (full scale),
        then to cableHot by +6 dB. Only sound is metered. */
    juce::Colour meterColour (float peak)
    {
        const auto& c = gallium::skin::get().colours;
        const float db = 20.0f * std::log10 (juce::jmax (peak, 1.0e-6f));

        if (db <= -24.0f)
            return c.cableLit;
        if (db <= 0.0f)
            return c.cableLit.interpolatedWith (c.cableLoud, (db + 24.0f) / 24.0f);
        return c.cableLoud.interpolatedWith (c.cableHot, juce::jmin (1.0f, db / 6.0f));
    }
}

void NodeGraphCanvas::timerCallback()
{
    // A node dragged into or out of a voice box changes what
    // plays per note; and each box shows how many voices are sounding.
    if (const auto sig = computeVoiceBoxSignature(); sig != voiceBoxSignature)
    {
        voiceBoxSignature = sig;
        if (onGraphChanged)
            onGraphChanged();
        repaint();
    }
    shownPlaying.resize (graph.voiceBoxes.size(), -1);
    for (size_t i = 0; i < graph.voiceBoxes.size(); ++i)
    {
        const int playing = graph.voiceBoxes[i].playing->load (std::memory_order_relaxed);
        if (playing != shownPlaying[i])
        {
            shownPlaying[i] = playing;
            repaint (graph.voiceBoxes[i].bounds.withHeight (34.0f).getSmallestIntegerContainer());
        }
    }

    showIdleNodes();

    // The overview setting changed: nodes switch at once.
    if (gallium::settings::get().simplifyZoomedOut != shownOverviewSetting)
        setViewZoom (viewZoom);

    // Cables are drawn at the thickness in Settings; redraw them all when it changes.
    const double thickness = gallium::settings::get().cableThickness;
    if (thickness != drawnCableThickness)
    {
        drawnCableThickness = thickness;
        repaint();
    }

    const auto mode = gallium::settings::get().cableActivity;
    const double now = juce::Time::getMillisecondCounterHiRes();
    const float dt = lastActivityTickMs > 0.0 ? (float) juce::jlimit (0.0, 0.1, (now - lastActivityTickMs) / 1000.0) : 0.0f;
    lastActivityTickMs = now;

    if (mode == gallium::settings::CableActivity::off)
    {
        if (! cableStates.empty())
        {
            cableStates.clear();
            repaint();
        }
        return;
    }

    const bool flowing = mode == gallium::settings::CableActivity::flow;
    const auto nowMs = juce::Time::getMillisecondCounter();
    std::unordered_map<const gallium::InputPort*, CableState> next;
    next.reserve (cableStates.size());

    forEachCable ([&] (juce::Point<float> from, juce::Point<float> to, const gallium::InputPort& in, const gallium::OutputPort& out)
    {
        if (in.recorded)
            return; // it carries nothing as the patch plays

        // A level that hasn't been measured lately means the audio stopped.
        const bool fresh = nowMs - out.levelTimeMs.load (std::memory_order_relaxed) < 250;
        const float target = fresh ? out.level.load (std::memory_order_relaxed) : 0.0f;

        const auto it = cableStates.find (&in);
        const CableState shown = it != cableStates.end() ? it->second : CableState();

        // Rises at once, falls over about a quarter of a second, like a meter's ballistics.
        CableState state;
        state.value = out.carriesValue.load (std::memory_order_relaxed);
        state.midi = out.kind.load (std::memory_order_relaxed) == gallium::SignalKind::midi;
        state.peak = target >= shown.peak ? target : shown.peak + (target - shown.peak) * juce::jmin (1.0f, dt / 0.25f);
        if (state.peak < 1.0e-5f)
            state.peak = 0.0f;

        // Louder signals flow faster: 18 px/s when faint, up to 70 px/s at full scale.
        const float intensity = intensityFor (state.peak, state.value);
        state.phase = std::fmod (shown.phase + dt * (18.0f + 52.0f * intensity), flowSpacing);
        next[&in] = state;

        const bool looksDifferent = state.value != shown.value
                                 || std::abs (intensity - intensityFor (shown.peak, shown.value)) > 0.01f
                                 || (! state.value && std::abs (state.peak - shown.peak) > 0.02f * juce::jmax (shown.peak, 0.05f));
        // The moving dots are too small to see in the zoomed-out overview,
        // so they aren't animated there: only a change of colour repaints.
        if (looksDifferent || (flowing && intensity > 0.02f && viewZoom >= overviewBelow))
        {
            const auto bounds = juce::Rectangle<float> (from, to).getUnion (cablePath (from, to).getBounds());
            repaint (bounds.expanded (6.0f + 2.5f * gallium::skin::get().shape.cableWidth * (float) thickness).getSmallestIntegerContainer()); // room for the glow
        }
    });

    cableStates.swap (next);
}

void NodeGraphCanvas::drawCable (juce::Graphics& g, juce::Point<float> from, juce::Point<float> to, juce::Colour colour,
                                  const CableState* state) const
{
    // MIDI cables aren't metered: lit while a note is held, in their own colour.
    const bool midiCable = state != nullptr && state->midi;
    const float activity = state == nullptr ? -1.0f : midiCable ? (state->peak > 0.01f ? 0.8f : 0.0f) : intensityFor (state->peak, state->value);
    const auto meter = state == nullptr ? colour
                     : midiCable ? gallium::skin::get().colours.cableMidi.brighter (0.35f)
                     : state->value ? gallium::skin::get().colours.cableLit : meterColour (state->peak);
    const auto path = cablePath (from, to);
    const auto& skin = gallium::skin::get();
    const auto& shape = skin.shape;
    const auto stroke = [] (float w) { return juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); };
    const float width = shape.cableWidth * (float) gallium::settings::get().cableThickness;

    // With activity: idle cables recede, lit ones take the lit colour and glow.
    const float lit = juce::jmax (0.0f, activity);
    if (activity >= 0.0f)
        colour = colour.withMultipliedAlpha (shape.cableIdle).interpolatedWith (meter, lit);

    // Zoomed out, a cable is a fraction of a pixel wide: one plain line, at
    // least most of a pixel, is all that shows (and a big patch has hundreds).
    if (viewZoom < overviewBelow)
    {
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (juce::jmax (width + lit * 0.5f, 0.7f / viewZoom)));
        return;
    }

    // A dark outline so a cable reads over nodes and other cables, a soft
    // glow, then the cable.
    if (shape.cableOutline > 0.0f)
    {
        g.setColour (skin.colours.shadow.withMultipliedAlpha (shape.cableOutline * (activity >= 0.0f ? juce::jmax (shape.cableIdle, lit) : 1.0f)));
        g.strokePath (path, stroke (width + 2.5f));
    }

    const float glow = shape.cableGlow + shape.cableLitGlow * lit;
    if (glow > 0.0f)
    {
        g.setColour (colour.withMultipliedAlpha (juce::jmin (1.0f, glow)));
        g.strokePath (path, stroke (width * (3.0f + lit)));
    }

    g.setColour (colour);
    g.strokePath (path, stroke (width + lit * 0.5f));

    // Dots travelling from the output to the input while a signal flows.
    if (lit > 0.02f && gallium::settings::get().cableActivity == gallium::settings::CableActivity::flow)
    {
        const float length = path.getLength();
        const float r = width * 0.5f + 1.2f;
        g.setColour (meter.brighter (0.5f).withMultipliedAlpha (0.35f + 0.6f * lit));
        for (float d = state->phase; d < length; d += flowSpacing)
        {
            const auto p = path.getPointAlongPath (d);
            g.fillEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f);
        }
    }
}

void NodeGraphCanvas::drawRecordingCable (juce::Graphics& g, juce::Point<float> from, juce::Point<float> to) const
{
    const auto& skin = gallium::skin::get();
    const float width = skin.shape.cableWidth * (float) gallium::settings::get().cableThickness;
    const float drawn = viewZoom < overviewBelow ? juce::jmax (width, 0.7f / viewZoom) : width;

    const float dashes[] = { 6.0f, 5.0f };
    juce::Path dashed;
    juce::PathStrokeType (drawn).createDashedStroke (dashed, cablePath (from, to), dashes, 2);
    g.setColour (skin.colours.portIn.withMultipliedAlpha (0.85f));
    g.fillPath (dashed);
}

void NodeGraphCanvas::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (auto* parent = getParentComponent())
        parent->mouseWheelMove (e.getEventRelativeTo (parent), wheel);
}

void NodeGraphCanvas::portDragStarted (NodeComponent& source, bool fromOutput, int portIndex, juce::Point<float> canvasPos)
{
    auto& sourceNode = source.getNode();

    if (fromOutput)
    {
        // Starting fresh from an output -- outputs can fan out to many
        // inputs, so there's no single existing wire to "pick up" the way
        // there is for an input.
        pending.active = true;
        pending.anchorNode = &sourceNode;
        pending.anchorIsOutput = true;
        pending.anchorPortIndex = portIndex;
        pending.currentPos = pending.startPos = canvasPos;
        pending.isNew = true;
        showDragTargets();
        repaint();
        return;
    }

    auto& in = *sourceNode.inputs[(size_t) portIndex];

    if (in.mode.load() == gallium::InputSourceMode::connection)
    {
        // This input is already wired up: pick up that wire at its *true*
        // origin (the output feeding it) and detach it from this input
        // right away, so the connection is genuinely gone if you release in
        // empty space -- same as unplugging a physical patch cable. If you
        // drop it on another input instead, portDragEnded() reconnects the
        // same output there.
        auto* originalSource = in.sourceNode.load();
        const int originalSourceIndex = in.sourceOutputIndex.load();

        graph.disconnect (sourceNode.id, portIndex);
        if (onGraphChanged)
            onGraphChanged();

        pending.active = originalSource != nullptr;
        pending.anchorNode = originalSource;
        pending.anchorIsOutput = true;
        pending.anchorPortIndex = originalSourceIndex;
        pending.currentPos = canvasPos;
        pending.isNew = false;
        showDragTargets();
        repaint();
        return;
    }

    // Empty input -- nothing to pick up, so just allow dragging out a brand
    // new connection from here (dropping on an output completes it).
    pending.active = true;
    pending.anchorNode = &sourceNode;
    pending.anchorIsOutput = false;
    pending.anchorPortIndex = portIndex;
    pending.currentPos = pending.startPos = canvasPos;
    pending.isNew = true;
    showDragTargets();
    repaint();
}

NodeComponent::DragKind NodeGraphCanvas::pendingKind() const
{
    if (! pending.active || pending.anchorNode == nullptr)
        return NodeComponent::DragKind::none;
    const auto& n = *pending.anchorNode;
    const int i = pending.anchorPortIndex;
    if (pending.anchorIsOutput)
        return juce::isPositiveAndBelow (i, (int) n.outputs.size()) && n.outputs[(size_t) i]->kind.load() == gallium::SignalKind::midi
                   ? NodeComponent::DragKind::midi : NodeComponent::DragKind::signal;
    return juce::isPositiveAndBelow (i, (int) n.inputs.size()) && n.inputs[(size_t) i]->acceptsMidi
               ? NodeComponent::DragKind::midi : NodeComponent::DragKind::signal;
}

void NodeGraphCanvas::showDragTargets()
{
    // Ports that can't take this cable fade back, and so does any node
    // with nowhere for it to go (the node it starts from stays as it is).
    const auto kind = pendingKind();
    for (auto& comp : nodeComponents)
    {
        comp->setDragKind (kind);
        const bool isAnchor = &comp->getNode() == pending.anchorNode;
        const bool useful = kind == NodeComponent::DragKind::none || isAnchor || comp->hasPortFor (kind, pending.anchorIsOutput);
        comp->setAlpha (useful ? (comp->getNode().idle ? idleAlpha : 1.0f) : 0.45f);
    }
}

void NodeGraphCanvas::clearDragTargets()
{
    for (auto& comp : nodeComponents)
    {
        comp->setDragKind (NodeComponent::DragKind::none);
        comp->setAlpha (comp->getNode().idle ? idleAlpha : 1.0f);
    }
}

void NodeGraphCanvas::showIdleNodes()
{
    if (pending.active)
        return; // faded for another reason meanwhile: see showDragTargets()
    for (auto& comp : nodeComponents)
        if (const float wanted = comp->getNode().idle ? idleAlpha : 1.0f; ! juce::approximatelyEqual (comp->getAlpha(), wanted))
            comp->setAlpha (wanted);
}

void NodeGraphCanvas::portDragged (juce::Point<float> canvasPos)
{
    if (! pending.active)
        return;

    pending.currentPos = canvasPos;
    if (const auto knob = knobAt (canvasPos); knob.node != nullptr)
    {
        const auto* control = knob.node->getKnob (knob.input);
        knobHighlight.setBounds (getLocalArea (knob.node, control->getBounds()).expanded (3));
        addAndMakeVisible (knobHighlight);
    }
    else
    {
        knobHighlight.setVisible (false);
    }
    repaint();
}

void NodeGraphCanvas::KnobHighlight::paint (juce::Graphics& g)
{
    g.setColour (gallium::skin::get().colours.cableActive);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f, 2.0f);
}

void NodeGraphCanvas::portDragEnded (juce::Point<float> canvasPos)
{
    if (! pending.active)
        return;

    const auto knob = knobAt (canvasPos);
    knobHighlight.setVisible (false);
    const auto kind = pendingKind();
    pending.active = false;
    clearDragTargets();
    static constexpr float hitRadius = 14.0f; // static: usable in the lambda below without capturing it (MSVC is picky)
    bool connected = false;
    const bool wantMidi = kind == NodeComponent::DragKind::midi;

    // A target on the *same* node as the anchor is allowed -- e.g.
    // reconnecting one of a node's inputs to another input on that same
    // node. Nothing here needs to special-case self-connections: a genuine
    // cycle (including a single-node self-loop) is already caught by
    // NodeGraph::compile()'s topological sort, which just marks the graph
    // invalid rather than producing an invalid RenderSequence.
    //
    // The nearest socket that can take it: they're close enough together to
    // be within reach of two. Not one that's under another node.
    NodeComponent* nearest = nullptr;
    int nearestPort = -1;
    float distance = hitRadius;
    for (auto& compPtr : nodeComponents)
    {
        auto& comp = *compPtr;
        const auto& target = comp.getNode();
        const int numPorts = (int) (pending.anchorIsOutput ? target.inputs.size() : target.outputs.size());
        for (int i = 0; i < numPorts; ++i)
        {
            const bool canTakeIt = pending.anchorIsOutput ? comp.isInputConnectable (i) && target.inputs[(size_t) i]->acceptsMidi == wantMidi
                                                          : (target.outputs[(size_t) i]->kind.load() == gallium::SignalKind::midi) == wantMidi;
            if (! canTakeIt)
                continue;
            const auto portPos = comp.getPosition().toFloat() + (pending.anchorIsOutput ? comp.getInputPortCenter (i) : comp.getOutputPortCenter (i));
            if (const float d = portPos.getDistanceFrom (canvasPos); d <= distance && nodeOnTopAt (portPos, &comp) == &comp)
            {
                nearest = &comp;
                nearestPort = i;
                distance = d;
            }
        }
    }
    if (nearest != nullptr)
        connected = pending.anchorIsOutput ? connect (*pending.anchorNode, pending.anchorPortIndex, nearest->getNode(), nearestPort)
                                           : connect (nearest->getNode(), nearestPort, *pending.anchorNode, pending.anchorPortIndex);

    // Dropped on a knob: it moves that, round where it is (see Modulation.h).
    // Afterwards, since it can add a node, and this is called by one of them.
    if (! connected && knob.node != nullptr)
        juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<NodeGraphCanvas> (this), source = pending.anchorNode->id, output = pending.anchorPortIndex,
                                          target = knob.node->getNode().id, input = knob.input, travel = knob.node->getMacroTarget (knob.input).travel]
        {
            if (safeThis == nullptr)
                return;
            if (auto* node = safeThis->graph.findNode (target); node != nullptr && juce::isPositiveAndBelow (input, (int) node->inputs.size()))
                safeThis->move (*node, input, source, output, travel);
        });

    // A new one dropped in empty space: something to plug it into. (Not a
    // small slip of the mouse on a socket.)
    const bool isOverNode = std::any_of (nodeComponents.begin(), nodeComponents.end(), [canvasPos] (const auto& c) { return c->getBounds().toFloat().expanded (hitRadius).contains (canvasPos); });
    if (! connected && ! isOverNode && pending.isNew && pending.startPos.getDistanceFrom (canvasPos) > 40.0f && onCableDropped)
    {
        dropped = Dropped { pending.anchorNode->id, pending.anchorPortIndex, pending.anchorIsOutput };
        onCableDropped (canvasPos);
    }

    // Otherwise there's nothing more to do. If this drag picked up an
    // existing wire, it was already disconnected in portDragStarted(), so
    // "do nothing here" correctly means "stays disconnected".
    if (connected && onGraphChanged)
        onGraphChanged();

    repaint();
}

std::pair<gallium::Node*, int> NodeGraphCanvas::findInput (const gallium::InputPort& port) const
{
    for (auto& n : graph.getNodes())
        for (int i = 0; i < (int) n->inputs.size(); ++i)
            if (n->inputs[(size_t) i].get() == &port)
                return { n.get(), i };
    return { nullptr, -1 };
}

void NodeGraphCanvas::move (gallium::Node& target, int input, const juce::String& sourceId, int output, const gallium::modulation::Travel& travel)
{
    auto* source = graph.findNode (sourceId);
    if (source == nullptr)
        return;
    const bool sawAll = isAllInView && isAllInView();
    const auto made = gallium::modulation::connect (graph, *source, output, target, input, travel);
    if (! made.added.empty())
        showAdded (made.added, target, sawAll);
    else if (made.done)
        graphChangedByNode();
}

void NodeGraphCanvas::showAdded (const std::vector<gallium::Node*>& nodes, gallium::Node& target, bool sawAll)
{
    if (nodes.empty())
        return;
    refreshFromGraph();
    selectedNodes = nodes; // so it's plain what's new
    syncSelectionVisuals();
    if (onGraphChanged)
        onGraphChanged();

    juce::Rectangle<float> area;
    if (const auto* comp = findComponentFor (&target))
        area = comp->getBounds().toFloat();
    for (auto* n : nodes)
        if (const auto* comp = findComponentFor (n))
            area = area.getUnion (comp->getBounds().toFloat());
    if (bringIntoView)
        bringIntoView (area, sawAll);
}

NodeGraphCanvas::Knob NodeGraphCanvas::knobAt (juce::Point<float> canvasPos) const
{
    if (pendingKind() != NodeComponent::DragKind::signal || ! pending.anchorIsOutput || isOverview())
        return {};
    auto* comp = nodeOnTopAt (canvasPos);
    const int input = comp != nullptr ? comp->getKnobAt (canvasPos - comp->getPosition().toFloat()) : -1;
    return { input >= 0 ? comp : nullptr, input };
}

NodeComponent* NodeGraphCanvas::nodeOnTopAt (juce::Point<float> canvasPos, NodeComponent* unlessOver) const
{
    auto* top = unlessOver;
    for (auto& comp : nodeComponents)
        if (comp->getBounds().toFloat().contains (canvasPos) && (top == nullptr || getIndexOfChildComponent (comp.get()) > getIndexOfChildComponent (top)))
            top = comp.get();
    return top;
}

bool NodeGraphCanvas::connect (const gallium::Node& from, int output, gallium::Node& to, int input)
{
    // A Sampler that's only now to be a recording, of something keys play, is
    // made at the one you last played, as when Resample makes one.
    auto* sampler = to.inputs[(size_t) input]->recorded ? dynamic_cast<gallium::SamplerNode*> (&to) : nullptr;
    const bool isNew = sampler != nullptr && ! sampler->isLinked() && ! sampler->hasRecording()
                       && gallium::resample::isPlayedByKeys (graph, gallium::resample::soundFrom (graph, from, output));

    if (! graph.connect (from.id, output, to.id, input))
        return false;
    if (const int key = isNew && componentContext.getLastKey ? componentContext.getLastKey() : -1; key >= 0)
        sampler->rootNote = key;
    return true;
}

bool NodeGraphCanvas::isNodeSelected (NodeComponent& source) const
{
    auto* n = &source.getNode();
    return std::find (selectedNodes.begin(), selectedNodes.end(), n) != selectedNodes.end();
}

void NodeGraphCanvas::selectOnlyNode (NodeComponent& source)
{
    selectedNodes.clear();
    selectedNodes.push_back (&source.getNode());
    syncSelectionVisuals();
}

juce::Rectangle<float> NodeGraphCanvas::selectNode (const juce::String& nodeId)
{
    auto* component = findComponentFor (graph.findNode (nodeId));
    if (component == nullptr)
        return {};
    selectOnlyNode (*component);
    return component->getBounds().toFloat();
}

juce::Rectangle<float> NodeGraphCanvas::getBoundsOfFed (const juce::String& nodeId) const
{
    const auto* node = graph.findNode (nodeId);
    juce::Rectangle<float> all;
    for (const auto& comp : nodeComponents)
        for (const auto& in : comp->getNode().inputs)
            if (in->mode.load() == gallium::InputSourceMode::connection && in->sourceNode.load() == node)
                all = all.isEmpty() ? comp->getBounds().toFloat() : all.getUnion (comp->getBounds().toFloat());
    return all;
}

void NodeGraphCanvas::toggleNodeSelected (NodeComponent& source)
{
    auto* n = &source.getNode();
    auto it = std::find (selectedNodes.begin(), selectedNodes.end(), n);

    if (it != selectedNodes.end())
        selectedNodes.erase (it);
    else
        selectedNodes.push_back (n);

    syncSelectionVisuals();
}

void NodeGraphCanvas::groupDragStarted()
{
    groupDragStartPositions.clear();
    groupDragStartPositions.reserve (selectedNodes.size());
    for (auto* n : selectedNodes)
        groupDragStartPositions.push_back (n->editorPosition);
}

void NodeGraphCanvas::groupDragged (juce::Point<float> canvasDelta)
{
    // Defensive: these are always snapshotted together immediately before
    // a drag begins (see groupDragStarted()), so this shouldn't ever
    // actually be out of step -- but silently doing nothing is a far
    // better failure mode here than indexing out of bounds if it somehow
    // were.
    if (groupDragStartPositions.size() != selectedNodes.size())
        return;

    // Snap to grid (a setting): move the whole group by the amount that
    // lands its first node on the grid, so the nodes keep their spacing.
    if (gallium::settings::get().snapToGrid && ! groupDragStartPositions.empty())
    {
        constexpr float step = 16.0f; // half the background grid's dot spacing
        const auto first = groupDragStartPositions.front() + canvasDelta;
        const juce::Point<float> snapped (std::round (first.x / step) * step, std::round (first.y / step) * step);
        canvasDelta += snapped - first;
    }

    for (size_t i = 0; i < selectedNodes.size(); ++i)
    {
        auto* n = selectedNodes[i];
        const auto newPos = groupDragStartPositions[i] + canvasDelta;
        n->editorPosition = newPos;

        if (auto* comp = findComponentFor (n))
            comp->setTopLeftPosition ((int) newPos.x, (int) newPos.y);
    }

    repaint(); // cables follow every moved node
}

void NodeGraphCanvas::deleteNodeRequested (NodeComponent& source)
{
    auto& n = source.getNode();
    if (onRequestDeleteNodeConfirmation)
        onRequestDeleteNodeConfirmation (n.id, n.displayName);
}

void NodeGraphCanvas::nodeMenuRequested (NodeComponent& source)
{
    if (! isNodeSelected (source))
        selectOnlyNode (source);

    auto* sub = selectedNodes.size() == 1 ? dynamic_cast<gallium::SubgraphNode*> (selectedNodes.front()) : nullptr;

    enum { open = 1, turn, cut, copy, duplicate, disconnect, remove, firstSound = 100 };

    // What it sounds like, or what goes into an Audio Out: one sound, or one for each output that isn't half of a pair.
    std::vector<gallium::resample::Sound> sounds;
    juce::StringArray soundNames;
    if (selectedNodes.size() == 1)
    {
        auto& n = *selectedNodes.front();
        if (dynamic_cast<gallium::AudioOutputNode*> (&n) != nullptr)
            sounds.push_back (gallium::resample::soundInto (n, 0));
        for (int i = 0; i < (int) n.outputs.size(); ++i)
        {
            if (n.outputs[(size_t) i]->kind.load() == gallium::SignalKind::midi)
                continue;
            auto sound = gallium::resample::soundFrom (graph, n, i);
            if (std::any_of (sounds.begin(), sounds.end(), [&sound] (const auto& s) { return s.leftOutput == sound.leftOutput; }))
                continue; // the other side of one it has already
            sounds.push_back (std::move (sound));
            soundNames.add (n.outputs[(size_t) i]->name);
        }
        if (! sounds.empty() && sounds.front().left == nullptr)
            sounds.clear();
        if (std::all_of (sounds.begin(), sounds.end(), [] (const auto& s) { return ! gallium::resample::isSound (s); }))
            sounds.clear(); // a MIDI In, a Constant: nothing to say about it
    }
    const auto withKeys = [] (int id, const juce::String& text, const juce::String& keys)
    {
        juce::PopupMenu::Item item (text);
        item.itemID = id;
        item.shortcutKeyDescription = keys;
        return item;
    };
    const auto command = [] (const char* letter)
    {
       #if JUCE_MAC
        return "Cmd+" + juce::String (letter);
       #else
        return "Ctrl+" + juce::String (letter);
       #endif
    };

    juce::PopupMenu menu;
    if (selectedNodes.size() > 1)
        menu.addSectionHeader (juce::String ((int) selectedNodes.size()) + " nodes");
    if (sub != nullptr)
    {
        menu.addItem (open, "Open", componentContext.openSubgraph != nullptr);
        menu.addSeparator();
    }
    if (sounds.size() == 1)
    {
        addResampleItem (menu, firstSound, sounds.front());
        menu.addSeparator();
    }
    else if (! sounds.empty())
    {
        juce::PopupMenu each;
        for (size_t i = 0; i < sounds.size(); ++i)
            addResampleItem (each, firstSound + (int) i, sounds[i], soundNames[(int) i]);
        menu.addSubMenu ("Resample", each);
        menu.addSeparator();
    }
    menu.addItem (withKeys (cut, "Cut", command ("X")));
    menu.addItem (withKeys (copy, "Copy", command ("C")));
    menu.addItem (withKeys (duplicate, "Duplicate", command ("D")));
    menu.addSeparator();
    // Off if any of them is on.
    const auto isOn = [] (const gallium::Node* n) { return n->canBeOff() && ! n->off.load(); };
    const bool turnsOff = std::any_of (selectedNodes.begin(), selectedNodes.end(), isOn);
    if (turnsOff || std::any_of (selectedNodes.begin(), selectedNodes.end(), [] (const gallium::Node* n) { return n->canBeOff(); }))
        menu.addItem (turn, turnsOff ? "Turn off" : "Turn on");
    menu.addItem (disconnect, "Disconnect cables");
    menu.addItem (withKeys (remove, "Delete", "Delete"));

    menu.showMenuAsync (gallium::editor::menuAtMouse (*this),
        [safeThis = juce::Component::SafePointer<NodeGraphCanvas> (this), id = selectedNodes.front()->id, sounds, turnsOff] (int result)
        {
            if (safeThis == nullptr)
                return;
            auto& canvas = *safeThis;
            if (juce::isPositiveAndBelow (result - firstSound, (int) sounds.size()))
            {
                canvas.resample (sounds[(size_t) (result - firstSound)]);
                return;
            }
            switch (result)
            {
                case open:
                    if (canvas.componentContext.openSubgraph) canvas.componentContext.openSubgraph (id);
                    break;
                case turn:
                    for (auto& c : canvas.nodeComponents)
                        if (canvas.isNodeSelected (*c))
                            c->setOff (turnsOff);
                    break;
                case cut:        canvas.cutSelected(); break;
                case copy:       canvas.copySelectedToClipboard(); break;
                case duplicate:  canvas.duplicateSelected(); break;
                case disconnect: canvas.disconnectSelected(); break;
                case remove:
                    if (canvas.onRequestDeleteSelection && ! canvas.selectedNodes.empty()) canvas.onRequestDeleteSelection();
                    break;
                default: break;
            }
        });
}

void NodeGraphCanvas::outputMenuRequested (NodeComponent& source, int outputIndex)
{
    auto& n = source.getNode();
    const auto sound = gallium::resample::soundFrom (graph, n, outputIndex);

    juce::Array<gallium::InputPort*> fed;
    for (auto& other : graph.getNodes())
        for (auto& in : other->inputs)
            if (in->mode.load() == gallium::InputSourceMode::connection && in->sourceNode.load() == &n && in->sourceOutputIndex.load() == outputIndex)
                fed.add (in.get());

    juce::PopupMenu menu;
    if (gallium::resample::isSound (sound))
    {
        addResampleItem (menu, 1, sound);
        menu.addSeparator();
    }
    menu.addItem (2, fed.size() > 1 ? "Disconnect its cables" : "Disconnect", ! fed.isEmpty());

    menu.showMenuAsync (gallium::editor::menuAtMouse (*this),
        [safeThis = juce::Component::SafePointer<NodeGraphCanvas> (this), id = n.id, outputIndex, sound] (int result)
        {
            if (safeThis == nullptr || result == 0)
                return;
            auto& canvas = *safeThis;
            if (result == 1)
            {
                canvas.resample (sound);
                return;
            }
            for (auto& other : canvas.graph.getNodes())
                for (int i = 0; i < (int) other->inputs.size(); ++i)
                    if (auto& in = *other->inputs[(size_t) i]; in.mode.load() == gallium::InputSourceMode::connection && in.sourceNode.load() != nullptr
                                                               && in.sourceNode.load()->id == id && in.sourceOutputIndex.load() == outputIndex)
                        canvas.graph.disconnect (other->id, i);
            canvas.graphChangedByNode();
        });
}

bool NodeGraphCanvas::showCableMenu (juce::Point<float> worldPos, float reach)
{
    // The nearest cable, if there's one close enough.
    const gallium::InputPort* nearest = nullptr;
    forEachCable ([&] (juce::Point<float> from, juce::Point<float> to, const gallium::InputPort& in, const gallium::OutputPort&)
    {
        if (! roughCableBounds (from, to).contains (worldPos))
            return;
        juce::Point<float> onCable;
        cablePath (from, to).getNearestPoint (worldPos, onCable);
        if (const float distance = onCable.getDistanceFrom (worldPos); distance <= reach)
        {
            reach = distance;
            nearest = &in;
        }
    });
    if (nearest == nullptr)
        return false;

    gallium::Node* into = nullptr;
    int input = -1;
    for (auto& n : graph.getNodes())
        for (int i = 0; i < (int) n->inputs.size(); ++i)
            if (n->inputs[(size_t) i].get() == nearest)
            {
                into = n.get();
                input = i;
            }
    if (into == nullptr)
        return false;

    const auto sound = gallium::resample::soundInto (*into, input);
    juce::PopupMenu menu;
    if (! nearest->recorded && gallium::resample::isSound (sound))
    {
        addResampleItem (menu, 1, sound);
        menu.addSeparator();
    }
    menu.addItem (2, nearest->recorded ? "Disconnect (keeps the recording)" : "Disconnect");

    menu.showMenuAsync (gallium::editor::menuAtMouse (*this),
        [safeThis = juce::Component::SafePointer<NodeGraphCanvas> (this), id = into->id, input, sound] (int result)
        {
            if (safeThis == nullptr || result == 0)
                return;
            if (result == 1)
            {
                safeThis->resample (sound);
                return;
            }
            safeThis->graph.disconnect (id, input);
            safeThis->graphChangedByNode();
        });
    return true;
}

void NodeGraphCanvas::addResampleItem (juce::PopupMenu& menu, int itemId, const gallium::resample::Sound& sound, const juce::String& text) const
{
    const auto why = componentContext.project != nullptr && componentContext.onResample
                         ? gallium::resample::whyNot (*componentContext.project, componentContext.path, sound) : juce::String();
    menu.addItem (itemId, why.isEmpty() ? text : text + " (" + why.toLowerCase().replace ("gallium", "Gallium") + ")", why.isEmpty() && componentContext.onResample != nullptr);
}

void NodeGraphCanvas::resample (const gallium::resample::Sound& sound)
{
    // The menu was open a while: only if all of it's still there.
    const auto isHere = [this] (const gallium::Node* n) { return n == nullptr || std::any_of (graph.getNodes().begin(), graph.getNodes().end(), [n] (const auto& other) { return other.get() == n; }); };
    if (sound.left == nullptr || ! isHere (sound.left) || ! isHere (sound.right) || ! componentContext.onResample)
        return;
    auto still = sound;
    still.into.clear();
    for (auto* in : sound.into)
        for (auto& n : graph.getNodes())
            for (auto& other : n->inputs)
                if (other.get() == in)
                    still.into.push_back (in);
    componentContext.onResample (still);
}

void NodeGraphCanvas::setViewZoom (float zoom)
{
    viewZoom = zoom;
    shownOverviewSetting = gallium::settings::get().simplifyZoomedOut;
    for (auto& comp : nodeComponents)
        comp->setOverview (isOverview(), zoom);
}

bool NodeGraphCanvas::isOverview() const
{
    return viewZoom < overviewBelow && gallium::settings::get().simplifyZoomedOut;
}

void NodeGraphCanvas::deleteNodeConfirmed (const juce::String& nodeId)
{
    deleteNodesConfirmed (juce::StringArray { nodeId });
}

juce::StringArray NodeGraphCanvas::getSelectedNodeIds() const
{
    juce::StringArray ids;
    for (const auto* n : selectedNodes)
        ids.add (n->id);
    return ids;
}

juce::String NodeGraphCanvas::getNodeName (const juce::String& nodeId) const
{
    if (const auto* n = graph.findNode (nodeId))
        return n->displayName;
    return {};
}

void NodeGraphCanvas::deleteNodesConfirmed (const juce::StringArray& nodeIds)
{
    for (const auto& nodeId : nodeIds)
    {
        // Scrubbed from the selection *before* the underlying Node is
        // destroyed below -- selectedNodes holds raw, non-owning pointers
        // specifically so a node's own removal is the only thing responsible
        // for keeping them from dangling (see this class's own header comment).
        if (auto* n = graph.findNode (nodeId))
            removeFromSelection (n);

        graph.takeOutArpeggiator (nodeId); // so what it played still plays
        graph.removeNode (nodeId);
    }

    refreshFromGraph();

    if (onGraphChanged)
        onGraphChanged();
}

void NodeGraphCanvas::removeFromSelection (gallium::Node* n)
{
    auto it = std::find (selectedNodes.begin(), selectedNodes.end(), n);
    if (it == selectedNodes.end())
        return;

    selectedNodes.erase (it);
    syncSelectionVisuals();
}

void NodeGraphCanvas::syncSelectionVisuals()
{
    for (auto& comp : nodeComponents)
        comp->setSelected (std::find (selectedNodes.begin(), selectedNodes.end(), &comp->getNode()) != selectedNodes.end());

    repaint();
}

void NodeGraphCanvas::clearSelection()
{
    if (selectedNodes.empty())
        return;

    selectedNodes.clear();
    syncSelectionVisuals();
}

void NodeGraphCanvas::beginMarqueeSelect()
{
    // ctrl/cmd-drag is the only gesture that ever reaches this, and every
    // ctrl-driven selection gesture in this model is additive (matching
    // ctrl-clicking individual nodes one at a time) -- so the rectangle's
    // own selection starts from whatever was already selected, not empty.
    marqueeBaseSelection = selectedNodes;
}

void NodeGraphCanvas::updateMarqueeSelect (juce::Rectangle<float> worldRect)
{
    // Recomputed from the base snapshot every call, not accumulated --
    // the rectangle can shrink as well as grow as the user drags, and a
    // node it no longer covers should drop back out, unless it was
    // already selected before this gesture even started.
    selectedNodes = marqueeBaseSelection;

    for (auto& comp : nodeComponents)
    {
        auto* n = &comp->getNode();
        if (std::find (selectedNodes.begin(), selectedNodes.end(), n) != selectedNodes.end())
            continue;

        if (worldRect.intersects (comp->getBounds().toFloat()))
            selectedNodes.push_back (n);
    }

    syncSelectionVisuals();
}

bool NodeGraphCanvas::isNearlyEmpty() const
{
    const auto& nodes = graph.getNodes();
    return std::count_if (nodes.begin(), nodes.end(), [] (const auto& n) { return dynamic_cast<const gallium::CommentNode*> (n.get()) == nullptr; }) <= 4;
}

juce::Rectangle<float> NodeGraphCanvas::getSelectionBounds() const
{
    juce::Rectangle<float> area;
    for (auto* n : selectedNodes)
        if (auto* comp = findComponentFor (n))
            area = area.isEmpty() ? comp->getBounds().toFloat() : area.getUnion (comp->getBounds().toFloat());
    return area;
}

juce::Rectangle<float> NodeGraphCanvas::getContentBounds() const
{
    // The canvas sits at the world origin, so its children's bounds are
    // world coordinates.
    juce::Rectangle<int> area;
    auto include = [&area] (juce::Rectangle<int> r) { area = area.isEmpty() ? r : area.getUnion (r); };
    for (auto& node : nodeComponents)
        include (node->getBounds());
    for (const auto& box : graph.voiceBoxes)
        include (box.bounds.toNearestInt());
    return area.toFloat();
}

void NodeGraphCanvas::copySelectedToClipboard() const
{
    if (! selectedNodes.empty())
        juce::SystemClipboard::copyTextToClipboard (getSelectionAsText());
}

void NodeGraphCanvas::cutSelected()
{
    if (selectedNodes.empty())
        return;
    copySelectedToClipboard();
    deleteNodesConfirmed (getSelectedNodeIds());
}

void NodeGraphCanvas::duplicateSelected()
{
    if (! selectedNodes.empty())
        insertFromText (getSelectionAsText(), std::nullopt);
}

void NodeGraphCanvas::pasteFromClipboard (juce::Point<float> worldPos)
{
    insertFromText (juce::SystemClipboard::getTextFromClipboard(), worldPos);
}

void NodeGraphCanvas::selectAll()
{
    selectedNodes.clear();
    for (auto& n : graph.getNodes())
        selectedNodes.push_back (n.get());
    syncSelectionVisuals();
}

void NodeGraphCanvas::disconnectSelected()
{
    const auto isSelected = [this] (const gallium::Node* n)
    {
        return std::find (selectedNodes.begin(), selectedNodes.end(), n) != selectedNodes.end();
    };

    for (auto& n : graph.getNodes())
        for (int i = 0; i < (int) n->inputs.size(); ++i)
        {
            const auto& in = *n->inputs[(size_t) i];
            if (in.mode.load() == gallium::InputSourceMode::connection && (isSelected (n.get()) || isSelected (in.sourceNode.load())))
                graph.disconnect (n->id, i);
        }

    if (onGraphChanged)
        onGraphChanged();
    repaint();
}

juce::String NodeGraphCanvas::getSelectionAsText() const
{
    std::vector<juce::String> ids;
    for (auto* n : selectedNodes)
        ids.push_back (n->id);

    const auto containsId = [&ids] (const juce::String& id)
    {
        return std::find (ids.begin(), ids.end(), id) != ids.end();
    };

    // A port reference is always "<nodeId>.<PortName>" -- the *last* dot
    // is what actually separates the two (matching GraphText.cpp's own
    // parseAndConnect(), the authoritative definition of this format),
    // since a port name is never expected to contain one but a node id
    // isn't strictly forbidden from it.
    const auto extractNodeId = [] (const juce::String& portRef) -> juce::String
    {
        const int dot = portRef.lastIndexOfChar ('.');
        return dot >= 0 ? portRef.substring (0, dot) : portRef;
    };

    const auto parsed = gallium::graphStateToVar (graph); // positions and sizes too

    juce::Array<juce::var> filteredNodes;
    if (auto* nodesArray = parsed.getProperty ("nodes", juce::var()).getArray())
        for (auto& nodeVar : *nodesArray)
            if (containsId (nodeVar.getProperty ("id", juce::var()).toString()))
                filteredNodes.add (nodeVar);

    std::vector<gallium::recordings::Kept> kept; // held on to until they're written down
    std::vector<juce::String> unplugged;

    // Inputs on a macro: where they're pasted, the macro may not exist, so
    // each keeps the number it has now, and which macro it was on goes
    // beside the nodes ("macros" would make new macros).
    juce::Array<juce::var> macroLinks;
    for (auto& nodeVar : filteredNodes)
    {
        const auto* n = graph.findNode (nodeVar.getProperty ("id", juce::var()).toString());
        if (n == nullptr)
            continue;

        for (auto& in : n->inputs)
        {
            const auto* macro = in->mode.load() == gallium::InputSourceMode::macro ? in->macroSource.load() : nullptr;
            if (macro == nullptr)
                continue;

            juce::DynamicObject::Ptr link = new juce::DynamicObject();
            link->setProperty ("macro", macro->id);
            link->setProperty ("name", macro->name);
            link->setProperty ("node", n->id);
            link->setProperty ("input", in->name);
            link->setProperty ("min", (double) in->macroRangeMin.load());
            link->setProperty ("max", (double) in->macroRangeMax.load());
            macroLinks.add (juce::var (link.get()));

            if (in->signalOnly)
                continue; // no number of its own: without the macro, it's as it was, unwired
            auto* obj = nodeVar.getDynamicObject();
            if (! obj->getProperty ("properties").isObject())
                obj->setProperty ("properties", juce::var (new juce::DynamicObject()));
            obj->getProperty ("properties").getDynamicObject()->setProperty (in->name, (double) in->getShown().now);
        }
    }

    // A voice box comes along if every node in it does.
    juce::Array<juce::var> boxes;
    if (auto* boxesArray = parsed.getProperty ("voiceboxes", juce::var()).getArray())
        for (auto& boxVar : *boxesArray)
            for (auto& box : graph.voiceBoxes)
            {
                if (box.id != boxVar.getProperty ("id", juce::var()).toString())
                    continue;
                const auto members = graph.nodesInVoiceBox (box);
                if (! members.empty() && std::all_of (members.begin(), members.end(), [&] (gallium::Node* n) { return containsId (n->id); }))
                    boxes.add (boxVar);
            }

    // A recording whose source stays behind is copied as it sounds now, as if
    // it had been unplugged.
    for (auto& nodeVar : filteredNodes)
    {
        const auto* sampler = dynamic_cast<const gallium::SamplerNode*> (graph.findNode (nodeVar.getProperty ("id", juce::var()).toString()));
        if (sampler == nullptr || ! sampler->isLinked() || ! sampler->hasRecording())
            continue;

        const auto staysBehind = [&containsId] (const gallium::InputPort& in)
        {
            const auto* source = in.mode.load() == gallium::InputSourceMode::connection ? in.sourceNode.load() : nullptr;
            return source != nullptr && ! containsId (source->id);
        };
        if (! staysBehind (sampler->recordLeft) && ! staysBehind (sampler->recordRight))
            continue;

        kept.emplace_back();
        const auto id = gallium::recordings::keep (*sampler->getCurrentSample(), kept.back());
        auto* obj = nodeVar.getDynamicObject();
        if (! obj->getProperty ("properties").isObject())
            obj->setProperty ("properties", juce::var (new juce::DynamicObject()));
        obj->getProperty ("properties").getDynamicObject()->setProperty ("recording", id);
        unplugged.push_back (sampler->id);
    }

    // Only a connection where *both* ends are in the copied set -- a
    // reference to a node outside the selection wouldn't exist once
    // pasted, and would otherwise make the whole paste fail to parse
    // (an unresolved connection target is a parse error, the same as a
    // hand-written one referencing a node that was never defined).
    juce::Array<juce::var> filteredConns;
    if (auto* connsArray = parsed.getProperty ("connections", juce::var()).getArray())
    {
        for (auto& connVar : *connsArray)
        {
            const juce::String fromId = extractNodeId (connVar.getProperty ("from", juce::var()).toString());
            const juce::String toPort = connVar.getProperty ("to", juce::var()).toString();
            const juce::String toId = extractNodeId (toPort);

            if (! containsId (fromId) || ! containsId (toId))
                continue;
            if (std::find (unplugged.begin(), unplugged.end(), toId) != unplugged.end())
                if (const auto* to = graph.findNode (toId); std::any_of (to->inputs.begin(), to->inputs.end(), [&] (const auto& in)
                    { return in->recorded && toPort == toId + "." + in->name; }))
                    continue; // one side of a recording, without the other
            filteredConns.add (connVar);
        }
    }

    juce::DynamicObject::Ptr root = new juce::DynamicObject();
    root->setProperty ("version", gallium::Project::formatVersion);
    root->setProperty ("nodes", filteredNodes);
    root->setProperty ("connections", filteredConns);
    if (! boxes.isEmpty())
        root->setProperty ("voiceboxes", boxes);
    if (! macroLinks.isEmpty())
        root->setProperty ("macrolinks", macroLinks);

    return gallium::sounds::addTo (gallium::recordings::toText (juce::var (root.get())), gallium::sounds::Carry::whatsNeeded);
}

void NodeGraphCanvas::insertFromText (const juce::String& text, std::optional<juce::Point<float>> worldPos)
{
    auto clipVar = juce::JSON::parse (text);
    auto* nodesArray = clipVar.getProperty ("nodes", juce::var()).getArray();
    if (nodesArray == nullptr || nodesArray->isEmpty())
        return; // not a recognisable Gallium graph snippet -- silently do nothing rather than a scary error for e.g. pasting unrelated text

    gallium::useNewSocketNames (clipVar); // copied out of an older Gallium

    const auto recordings = gallium::recordings::fromVar (clipVar.getProperty ("recordings", juce::var())); // held on to until the Samplers that play them are here
    auto sounds = gallium::sounds::fromVar (clipVar.getProperty ("sounds", juce::var()));
    gallium::sounds::resolve (clipVar, {}, sounds);

    // A fresh, graph-unique id for every node in the clipboard, written
    // into this parsed JSON structure *before* any of it is handed to
    // parseGraphFromText() -- Node::id is `const`, set once at
    // construction from exactly this JSON, so there's no way to rename a
    // Node after the fact; the remap has to happen here, at the text
    // level, or not at all. This graph almost certainly already has
    // nodes under the ids the copy was made from (pasting back into the
    // same graph it was copied from is the common case, not an edge
    // case), and a collision would silently misconnect during parsing
    // rather than just look wrong, so this isn't optional.
    std::unordered_map<juce::String, juce::String> idRemap;

    // Ids claimed by this paste so far but not yet added to `graph` --
    // NodeGraph::generateUniqueId() only ever checks against the *live*
    // graph, which none of these pasted nodes are in yet (that happens in
    // a later loop, after parsing), so two pasted nodes sharing the same
    // old prefix (e.g. two "Math" nodes) would otherwise both land on the
    // exact same candidate: it's a deterministic scan against state that
    // hasn't changed between the two calls, so simply retrying it
    // wouldn't even terminate. Scanning suffixes locally here, the same
    // way generateUniqueId() itself does but also checking this list, is
    // what actually avoids that.
    std::vector<juce::String> reservedThisPaste;

    for (auto& nodeVar : *nodesArray)
    {
        const juce::String oldId = nodeVar.getProperty ("id", juce::var()).toString();
        if (oldId.isEmpty())
            continue;

        const juce::String prefix = oldId.upToLastOccurrenceOf ("-", false, false);

        juce::String newId;
        int suffix = 1;
        do
        {
            newId = prefix + "-" + juce::String (suffix++);
        } while (graph.findNode (newId) != nullptr
                 || std::find (reservedThisPaste.begin(), reservedThisPaste.end(), newId) != reservedThisPaste.end());

        reservedThisPaste.push_back (newId);
        idRemap[oldId] = newId;

        if (auto* obj = nodeVar.getDynamicObject())
            obj->setProperty ("id", newId);
    }

    // A port reference is always "<nodeId>.<PortName>" -- see
    // copySelectedToClipboard()'s own comment on why the *last* dot is
    // what actually separates the two.
    const auto remapPortRef = [&idRemap] (const juce::String& portRef) -> juce::String
    {
        const int dot = portRef.lastIndexOfChar ('.');
        if (dot < 0)
            return portRef;

        const auto it = idRemap.find (portRef.substring (0, dot));
        return it != idRemap.end() ? (it->second + portRef.substring (dot)) : portRef;
    };

    if (auto* connsArray = clipVar.getProperty ("connections", juce::var()).getArray())
    {
        for (auto& connVar : *connsArray)
        {
            auto* obj = connVar.getDynamicObject();
            if (obj == nullptr)
                continue;

            const juce::String from = connVar.getProperty ("from", juce::var()).toString();
            const juce::String to = connVar.getProperty ("to", juce::var()).toString();

            obj->setProperty ("from", remapPortRef (from));
            obj->setProperty ("to", remapPortRef (to));
        }
    }

    // A pasted Subgraph node linked to a saved graph stays linked; one
    // using a draft (which only ever has one owner) gets its own copy of
    // that draft -- see Project::definitionForCopy().
    if (componentContext.project != nullptr)
    {
        for (auto& nodeVar : *nodesArray)
        {
            if (! nodeVar.getProperty ("type", juce::var()).toString().equalsIgnoreCase ("Subgraph"))
                continue;
            if (auto* props = nodeVar.getProperty ("properties", juce::var()).getDynamicObject())
                props->setProperty ("graph", componentContext.project->definitionForCopy (props->getProperty ("graph").toString()));
        }
    }

    // An Audio Out can't be pasted into a subgraph, or into a graph that already has one.
    if (! canAddNode (gallium::NodeType::audioOutput))
    {
        juce::StringArray dropped;
        for (int i = nodesArray->size(); --i >= 0;)
        {
            const auto& nodeVar = (*nodesArray)[i];
            if (gallium::nodeTypeFromIdentifier (nodeVar.getProperty ("type", juce::var()).toString()) == gallium::NodeType::audioOutput)
            {
                dropped.add (nodeVar.getProperty ("id", juce::var()).toString());
                nodesArray->remove (i);
            }
        }

        if (nodesArray->isEmpty())
            return;

        if (auto* connsArray = clipVar.getProperty ("connections", juce::var()).getArray())
            for (int i = connsArray->size(); --i >= 0;)
            {
                const auto to = (*connsArray)[i].getProperty ("to", juce::var()).toString();
                if (dropped.contains (to.upToLastOccurrenceOf (".", false, false)))
                    connsArray->remove (i);
            }
    }

    const auto parseContext = componentContext.project != nullptr ? componentContext.project->makeParseContext()
                                                                  : gallium::GraphParseContext();

    // Laid out as it was copied. Text written by hand has no positions, and
    // gets a layout of its own.
    const bool hasPositions = std::all_of (nodesArray->begin(), nodesArray->end(),
                                           [] (const juce::var& n) { return n.hasProperty ("x") && n.hasProperty ("y"); });
    auto parsed = hasPositions ? gallium::parseGraphStateVar (clipVar, parseContext)
                               : gallium::parseGraphFromVar (clipVar, parseContext);
    if (! parsed.success || parsed.graph == nullptr)
        return;

    const auto& pastedNodes = parsed.graph->getNodes();
    if (pastedNodes.empty())
        return;

    juce::Point<float> offset;
    if (worldPos.has_value())
    {
        float minX = std::numeric_limits<float>::max(), minY = minX;
        float maxX = std::numeric_limits<float>::lowest(), maxY = maxX;
        for (auto& n : pastedNodes)
        {
            minX = juce::jmin (minX, n->editorPosition.x);
            minY = juce::jmin (minY, n->editorPosition.y);
            maxX = juce::jmax (maxX, n->editorPosition.x);
            maxY = juce::jmax (maxY, n->editorPosition.y);
        }
        offset = *worldPos - juce::Point<float> ((minX + maxX) * 0.5f, (minY + maxY) * 0.5f);
    }

    // Never exactly on top of a node that's already there, such as the last
    // paste of the same thing.
    const auto isCovered = [this, &pastedNodes, &offset]
    {
        const auto first = pastedNodes.front()->editorPosition + offset;
        for (auto& n : graph.getNodes())
            if (n->editorPosition.getDistanceFrom (first) < 4.0f)
                return true;
        return false;
    };
    // (Up to a point: text from elsewhere can put things anywhere.)
    for (int tries = 0; tries < 1000 && isCovered(); ++tries)
        offset += { 32.0f, 32.0f };

    // A voice box takes in whatever is inside it, so one that's pasted goes
    // below what's in its way.
    const auto boxInTheWay = [this, &parsed, &offset]
    {
        for (auto& pasted : parsed.graph->voiceBoxes)
        {
            const auto area = pasted.bounds + offset;
            for (auto& box : graph.voiceBoxes)
                if (box.bounds.intersects (area))
                    return true;
            for (auto& comp : nodeComponents)
                if (comp->getBounds().toFloat().intersects (area))
                    return true;
        }
        return false;
    };
    for (int tries = 0; tries < 1000 && hasPositions && boxInTheWay(); ++tries)
        offset.y += 64.0f;

    for (auto& n : pastedNodes)
    {
        // n->id is already correct -- generated and written into the JSON
        // before any Node was constructed (see above).
        n->editorPosition += offset;
        graph.addNode (n);
    }

    if (hasPositions)
        for (auto box : parsed.graph->voiceBoxes)
        {
            int k = 1;
            while (findVoiceBox ("voicebox-" + juce::String (k)) != nullptr)
                ++k;
            box.id = "voicebox-" + juce::String (k);
            box.bounds += offset;
            graph.voiceBoxes.push_back (box);
        }

    // Back on the macros they were on, where those are here.
    if (auto* links = clipVar.getProperty ("macrolinks", juce::var()).getArray())
        for (auto& link : *links)
        {
            const auto it = idRemap.find (link.getProperty ("node", juce::var()).toString());
            auto* macro = graph.findMacro (link.getProperty ("macro", juce::var()).toString());
            auto* n = it != idRemap.end() ? graph.findNode (it->second) : nullptr;
            if (n == nullptr || macro == nullptr || macro->name != link.getProperty ("name", juce::var()).toString())
                continue;

            for (int i = 0; i < (int) n->inputs.size(); ++i)
                if (n->inputs[(size_t) i]->name == link.getProperty ("input", juce::var()).toString())
                    graph.attachMacroToPort (macro->id, n->id, i, (float) (double) link.getProperty ("min", 0.0), (float) (double) link.getProperty ("max", 1.0));
        }

    if (onGraphChanged)
        onGraphChanged();

    refreshFromGraph();

    // Lands already selected, so it's immediately obvious what just
    // happened and ready to drag into place without an extra click.
    selectedNodes.clear();
    for (auto& n : pastedNodes)
        selectedNodes.push_back (n.get());
    syncSelectionVisuals();

    if (onInserted)
        onInserted();
}

// ---------------------------------------------------------------------------
// Voice boxes

gallium::NodeGraph::VoiceBox* NodeGraphCanvas::findVoiceBox (const juce::String& id)
{
    for (auto& b : graph.voiceBoxes)
        if (b.id == id)
            return &b;
    return nullptr;
}

void NodeGraphCanvas::refreshVoiceBoxHandles()
{
    voiceBoxHandles.clear();
    for (auto& box : graph.voiceBoxes)
    {
        auto h = std::make_unique<VoiceBoxHandle> (*this, box.id);
        h->setBounds (box.bounds.getSmallestIntegerContainer());
        addAndMakeVisible (*h);
        h->toBack();
        voiceBoxHandles.push_back (std::move (h));
    }
    voiceBoxSignature = computeVoiceBoxSignature();
}

juce::String NodeGraphCanvas::computeVoiceBoxSignature() const
{
    juce::String sig;
    for (auto& box : graph.voiceBoxes)
    {
        sig << box.id << ":" << box.voices << "[";
        for (auto* n : graph.nodesInVoiceBox (box))
            sig << n->id << ",";
        sig << "]";
    }
    return sig;
}

void NodeGraphCanvas::voiceBoxEdited()
{
    voiceBoxSignature = computeVoiceBoxSignature();
    repaint();
    if (onGraphChanged)
        onGraphChanged();
}

void NodeGraphCanvas::addVoiceBoxAt (juce::Point<float> worldPos)
{
    gallium::NodeGraph::VoiceBox box;
    int k = 1;
    while (findVoiceBox ("voicebox-" + juce::String (k)) != nullptr)
        ++k;
    box.id = "voicebox-" + juce::String (k);
    box.bounds = { worldPos.x, worldPos.y, 720.0f, 460.0f };

    if (! selectedNodes.empty())
    {
        juce::Rectangle<float> around;
        for (auto* n : selectedNodes)
            if (auto* comp = findComponentFor (n))
                around = around.isEmpty() ? comp->getBounds().toFloat() : around.getUnion (comp->getBounds().toFloat());
        box.bounds = around.withTrimmedTop (-boxHeaderHeight - 24.0f).expanded (36.0f, 0.0f).withTrimmedBottom (-36.0f);
    }

    graph.voiceBoxes.push_back (box);
    refreshFromGraph();
    voiceBoxEdited();
}

void NodeGraphCanvas::drawVoiceBoxes (juce::Graphics& g) const
{
    const auto colour = voiceBoxColour();
    const auto clip = g.getClipBounds().toFloat();

    for (size_t i = 0; i < graph.voiceBoxes.size(); ++i)
    {
        const auto& box = graph.voiceBoxes[i];
        const auto r = box.bounds;
        if (! clip.intersects (r.expanded (4.0f)))
            continue;

        g.setColour (colour.withAlpha (0.07f));
        g.fillRoundedRectangle (r, 12.0f);

        juce::Path header;
        header.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), boxHeaderHeight, 12.0f, 12.0f, true, true, false, false);
        g.setColour (colour.withAlpha (0.16f));
        g.fillPath (header);

        juce::Path outline;
        outline.addRoundedRectangle (r.reduced (0.75f), 12.0f);
        juce::Path dashed;
        const float dashes[] = { 8.0f, 5.0f };
        juce::PathStrokeType (1.5f).createDashedStroke (dashed, outline, dashes, 2);
        g.setColour (colour.withAlpha (0.75f));
        g.fillPath (dashed);

        // Header: what it is, and its voices.
        const int playing = box.playing->load (std::memory_order_relaxed);
        g.setColour (colour.brighter (0.4f));
        g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        g.drawText ("Voice Box", r.withHeight (boxHeaderHeight).reduced (14.0f, 0.0f), juce::Justification::centredLeft);
        g.setFont (juce::FontOptions (13.0f));
        g.setColour (colour.withAlpha (0.85f));
        g.drawText ("plays once per note", r.withHeight (boxHeaderHeight).reduced (14.0f, 0.0f).withTrimmedLeft (90.0f),
                    juce::Justification::centredLeft);
        juce::String right = juce::String (box.voices) + (box.voices == 1 ? " voice" : " voices") + juce::String::fromUTF8 ("  ▾");
        if (playing > 0)
            right = juce::String (playing) + " playing  ·  " + right;
        g.setColour (colour.brighter (0.4f));
        g.drawText (right, voicesLabelArea (r).reduced (14.0f, 0.0f), juce::Justification::centredRight);

        // Resize grip.
        g.setColour (colour.withAlpha (0.7f));
        for (float d : { 6.0f, 11.0f })
            g.drawLine (r.getRight() - d, r.getBottom() - 3.0f, r.getRight() - 3.0f, r.getBottom() - d, 1.5f);
    }
}

} // namespace gallium::editor
