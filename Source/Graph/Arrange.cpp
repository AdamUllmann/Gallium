#include "Arrange.h"
#include "CanvasGeometry.h"
#include "../Nodes/ArpeggiatorNode.h"
#include "../Nodes/AudioToMidiNode.h"
#include "../Nodes/DelayNode.h"
#include "../Nodes/GraphIONodes.h"
#include "../Nodes/MidiInNode.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/RandomNode.h"
#include "../Nodes/RangeNode.h"
#include "../Nodes/SamplerNode.h"
#include "../Nodes/SubgraphNode.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace gallium
{

namespace
{
    constexpr float gap = 40.0f;

    juce::Point<float> roughSize (const Node& node)
    {
        if (node.editorWidth > 0.0f && node.editorHeight > 0.0f)
            return { node.editorWidth, node.editorHeight };
        if (node.drawnWidth > 0.0f && node.drawnHeight > 0.0f)
            return { node.drawnWidth, node.drawnHeight };

        // Its sockets: those with a knob on their line start below the outputs,
        // which are beside the others. Then whatever else it has.
        const auto sockets = [] (int plain, int withKnob, int outputs) { return 40.0f + 20.0f * (float) juce::jmax (plain, outputs) + 26.0f * (float) withKnob; };
        const auto isFed = [] (const InputPort& in) { return in.mode.load() != InputSourceMode::constant; };
        const int numInputs = (int) node.inputs.size(), numOutputs = (int) node.outputs.size();
        const auto shownOutputs = [numOutputs] (bool withValues) { return withValues ? numOutputs : 1; };

        const auto type = identifyNodeType (node);
        const auto height = [&]() -> float
        {
            switch (type)
            {
                case NodeType::arpeggiator:
                {
                    const bool values = dynamic_cast<const ArpeggiatorNode&> (node).showValues;
                    return juce::jmax (sockets (1, 5, 1), sockets (0, 0, shownOutputs (values))) + 190.0f;
                }
                case NodeType::audioToMidi:
                {
                    const bool values = dynamic_cast<const AudioToMidiNode&> (node).showValues;
                    return sockets (1, 3, 1) + 20.0f * (float) (shownOutputs (values) - 1) + 156.0f;
                }
                case NodeType::sampler:
                {
                    const auto& sampler = dynamic_cast<const SamplerNode&> (node);
                    const bool isPlayed = isFed (sampler.midiInput) || sampler.followMidiPitch.load();
                    return sockets (3, 4, 3) + 144.0f + (isPlayed ? 40.0f : 0.0f) + (sampler.isLinked() ? sampler.recordingHearsNotes ? 48.0f : 26.0f : 0.0f);
                }
                case NodeType::oscillator:
                {
                    const auto& osc = dynamic_cast<const OscillatorNode&> (node);
                    const bool isTable = osc.getWaveform() == OscillatorNode::Waveform::wavetable, isHz = osc.getFrequencyMode() == OscillatorNode::FrequencyMode::hz;
                    const bool isPlayed = isFed (osc.midiInput) || osc.frequencyInput.mode.load() == InputSourceMode::midi;
                    const auto count = [] (std::initializer_list<bool> these) { return (int) std::count (these.begin(), these.end(), true); };
                    const auto isWired = [] (const InputPort& in) { return in.mode.load() == InputSourceMode::connection; };
                    const int knobs = 3 + count ({ (isPlayed && osc.getPolyMode() && isHz) || isFed (osc.startPhaseInput), isTable || isWired (osc.tablePositionInput), isTable || isWired (osc.tableBlendInput) });
                    const auto asked = isHz && osc.getUnison() > 1 ? osc.shownSockets.load() : 0;
                    const int unisonSockets = count ({ isWired (osc.spreadInput) || (asked & 1) != 0, isWired (osc.widthInput) || (asked & 2) != 0, isWired (osc.blendInput) || (asked & 4) != 0,
                                                       isWired (osc.tableSpreadInput) || (asked & 8) != 0, isWired (osc.phaseSpreadInput) || (asked & 16) != 0 });
                    return sockets (2, knobs + osc.getNumWarps(), 1) + 20.0f * (float) unisonSockets + (isTable ? 192.0f : 114.0f) + (isHz ? 0.0f : 24.0f) + (isHz && osc.getUnison() > 1 ? 120.0f : 0.0f);
                }
                case NodeType::random:      return sockets (0, 2, 1) + 74.0f + (dynamic_cast<const RandomNode&> (node).getTimeMode() == RandomNode::TimeMode::bpm ? 24.0f : 0.0f);
                case NodeType::delay:       return sockets (1, 1, 1) + (dynamic_cast<const DelayNode&> (node).getTimeMode() == DelayNode::TimeMode::bpm ? 50.0f : 4.0f);
                case NodeType::range:       return sockets (1, dynamic_cast<const RangeNode&> (node).getLogMode() ? 3 : 2, 1) + 88.0f;
                case NodeType::envelope:    return sockets (2, 4, 1) + 150.0f;
                case NodeType::visualizer:  return sockets (2, 0, 0) + 250.0f;
                case NodeType::midiIn:      return sockets (0, 0, shownOutputs (dynamic_cast<const MidiInNode&> (node).showValues)) + 131.0f;
                case NodeType::shaper:      return sockets (1, 2, 1) + 100.0f;
                case NodeType::filter:      return sockets (1, 2, 1) + 90.0f;
                case NodeType::feedback:    return sockets (1, 2, 1) + 4.0f;
                case NodeType::math:        return sockets (2, 0, 1) + 32.0f;
                case NodeType::constant:    return sockets (0, 0, 1) + 30.0f;
                case NodeType::graphInput:  return sockets (0, 0, 1) + (dynamic_cast<const GraphInputNode&> (node).isMidi() ? 78.0f : 102.0f);
                case NodeType::graphOutput: return sockets (1, 0, 0) + 54.0f;
                case NodeType::audioInput:
                case NodeType::audioOutput: return sockets (numInputs, 0, numOutputs);
                case NodeType::comment:     return 140.0f;
                case NodeType::subgraph:
                {
                    const int knobs = (int) dynamic_cast<const SubgraphNode&> (node).getInnerGraph().getMacros().size();
                    return sockets (numInputs - knobs, knobs, numOutputs) + 66.0f;
                }
            }
            return 200.0f;
        };
        return { widthOf (type), height() };
    }

    /** Moves `node` down until it's clear of `others`. */
    void moveClear (Node& node, const std::vector<const Node*>& others)
    {
        for (bool moved = true; moved;)
        {
            moved = false;
            const auto mine = roughBounds (node).expanded (gap * 0.25f);
            for (auto* other : others)
                if (other != &node && mine.intersects (roughBounds (*other)))
                {
                    node.editorPosition.y = roughBounds (*other).getBottom() + gap;
                    moved = true;
                    break;
                }
        }
    }
}

float widthOf (NodeType type) noexcept
{
    switch (type)
    {
        case NodeType::arpeggiator: return 340.0f; // for its steps
        case NodeType::audioInput:
        case NodeType::audioOutput:
        case NodeType::graphInput:
        case NodeType::graphOutput:
        case NodeType::math:        return 190.0f; // nothing with a knob in them
        case NodeType::oscillator: case NodeType::constant:   case NodeType::filter:   case NodeType::shaper:
        case NodeType::range:      case NodeType::delay:      case NodeType::feedback: case NodeType::sampler:
        case NodeType::visualizer: case NodeType::random:     case NodeType::envelope: case NodeType::midiIn:
        case NodeType::audioToMidi: case NodeType::comment:   case NodeType::subgraph: break;
    }
    return standardNodeWidth;
}

void makeRoomForWidths (const juce::var& graph)
{
    const auto widthBefore = [] (NodeType type)
    {
        switch (type)
        {
            case NodeType::sampler: case NodeType::midiIn: case NodeType::audioToMidi: return 220.0f;
            case NodeType::oscillator: case NodeType::constant: case NodeType::filter:  case NodeType::shaper: case NodeType::range:
            case NodeType::delay:      case NodeType::feedback: case NodeType::random:  return 190.0f;
            case NodeType::subgraph:                                                    return 210.0f;
            case NodeType::visualizer: case NodeType::comment:  case NodeType::envelope: return 260.0f;
            case NodeType::arpeggiator: case NodeType::audioInput: case NodeType::audioOutput:
            case NodeType::graphInput:  case NodeType::graphOutput: case NodeType::math: break;
        }
        return widthOf (type);
    };

    auto* nodes = graph.getProperty ("nodes", juce::var()).getArray();
    if (nodes == nullptr)
        return;
    struct Placed { double x, before, now; };
    std::vector<Placed> placed;
    std::vector<double> edges; // everything that moves
    for (auto& node : *nodes)
    {
        const auto type = nodeTypeFromIdentifier (node.getProperty ("type", juce::var()).toString());
        if (! type.has_value() || ! node.hasProperty ("x") || node.getDynamicObject() == nullptr)
            return; // it has no layout of its own
        if (*type == NodeType::comment && ! node.hasProperty ("editorwidth")) // as wide as it was, so its text still fits
        {
            node.getDynamicObject()->setProperty ("editorwidth", 260.0);
            node.getDynamicObject()->setProperty ("editorheight", 140.0);
        }
        const double x = node.getProperty ("x", 0.0), own = node.getProperty ("editorwidth", 0.0);
        if (! std::isfinite (x))
            return;
        placed.push_back ({ x, own > 0.0 ? own : (double) widthBefore (*type), own > 0.0 ? own : (double) widthOf (*type) });
        edges.push_back (x);
    }

    auto* boxes = graph.getProperty ("voiceboxes", juce::var()).getArray();
    const auto rightOf = [] (const juce::var& box) { return (double) box.getProperty ("x", 0.0) + (double) box.getProperty ("w", 600.0); };
    if (boxes != nullptr)
        for (const auto& box : *boxes)
            for (const double x : { (double) box.getProperty ("x", 0.0), rightOf (box) })
            {
                if (! std::isfinite (x))
                    return;
                edges.push_back (x);
            }

    // From left to right: whatever was clear of a node on its left stays clear
    // of it, and as near to it as it was, up to a point. What's further right
    // goes over by at least as much, so the order never changes.
    std::sort (edges.begin(), edges.end());
    std::map<double, double> to;
    double shift = 0.0;
    for (const double x : edges)
    {
        for (const auto& n : placed)
            if (const double space = x - n.x - n.before; space >= 0.0)
                shift = juce::jmax (shift, std::ceil (to.at (n.x) + n.now + juce::jmin (space, 20.0) - x));
        to[x] = x + shift;
    }
    if (shift <= 0.0)
        return;

    for (auto& node : *nodes)
        node.getDynamicObject()->setProperty ("x", to.at (node.getProperty ("x", 0.0)));
    if (boxes != nullptr)
        for (auto& box : *boxes)
            if (auto* o = box.getDynamicObject())
            {
                const double left = to.at (box.getProperty ("x", 0.0)), right = to.at (rightOf (box));
                o->setProperty ("x", left);
                o->setProperty ("w", right - left);
            }
}

juce::Rectangle<float> roughBounds (const Node& node)
{
    const auto size = roughSize (node);
    return { node.editorPosition.x, node.editorPosition.y, size.x, size.y };
}

void arrangeAsBefore (NodeGraph& edited, const NodeGraph& before)
{
    std::vector<const Node*> placed;
    std::vector<Node*> fresh;

    for (auto& n : edited.getNodes())
    {
        const auto* old = before.findNode (n->id);
        if (old == nullptr || identifyNodeType (*old) != identifyNodeType (*n))
        {
            fresh.push_back (n.get());
            continue;
        }
        n->editorPosition = old->editorPosition;
        n->editorWidth = old->editorWidth;
        n->editorHeight = old->editorHeight;
        placed.push_back (n.get());
    }

    for (auto& box : edited.voiceBoxes)
        for (auto& old : before.voiceBoxes)
            if (old.id == box.id)
                box.bounds = old.bounds;

    if (placed.empty())
        return;

    const auto isPlaced = [&placed] (const Node* n) { return std::find (placed.begin(), placed.end(), n) != placed.end(); };

    // Each round places what's wired to something already placed: to the
    // right of what feeds it, or else to the left of what it feeds.
    while (! fresh.empty())
    {
        Node* next = nullptr;
        juce::Point<float> where;

        for (auto* n : fresh)
        {
            for (auto& in : n->inputs)
                if (auto* source = in->mode.load() == InputSourceMode::connection ? in->sourceNode.load() : nullptr; source != nullptr && isPlaced (source))
                {
                    next = n;
                    where = { roughBounds (*source).getRight() + gap * 1.5f, source->editorPosition.y };
                    break;
                }
            if (next != nullptr)
                break;

            for (auto& other : edited.getNodes())
            {
                if (! isPlaced (other.get()))
                    continue;
                for (auto& in : other->inputs)
                    if (in->mode.load() == InputSourceMode::connection && in->sourceNode.load() == n)
                    {
                        next = n;
                        where = { other->editorPosition.x - roughSize (*n).x - gap * 1.5f, other->editorPosition.y };
                    }
            }
            if (next != nullptr)
                break;
        }

        if (next == nullptr) // wired to nothing that's there: under everything
        {
            next = fresh.front();
            auto all = roughBounds (*placed.front());
            for (auto* n : placed)
                all = all.getUnion (roughBounds (*n));
            where = { all.getX(), all.getBottom() + gap * 1.5f };
        }

        next->editorPosition = where;
        moveClear (*next, placed);
        placed.push_back (next);
        fresh.erase (std::find (fresh.begin(), fresh.end(), next));
    }
}

void placeAfter (NodeGraph& graph, Node& fresh, const Node& source, bool perNote)
{
    const auto from = roughBounds (source);
    const auto corner = [] (const Node& n) { return n.editorPosition + juce::Point<float> (1.0f, 1.0f); }; // what a voice box goes by
    const auto space = gap * 1.5f;
    fresh.editorPosition = { from.getRight() + space, from.getY() };
    if (perNote)
        fresh.editorPosition.y -= 62.0f; // so the cable with its notes, which comes from further left, passes over the source and not behind it

    std::vector<const Node*> others;
    for (auto& n : graph.getNodes())
        if (n.get() != &fresh)
            others.push_back (n.get());

    const auto isFree = [&others] (juce::Rectangle<float> area)
    {
        return std::none_of (others.begin(), others.end(), [&area] (const Node* n) { return area.intersects (roughBounds (*n)); });
    };

    if (! isFree (roughBounds (fresh).expanded (gap * 0.25f)))
    {
        // Everything to the right goes over by as much as it takes; a voice
        // box reaching across gets wider, so it still holds what it held.
        float nearest = std::numeric_limits<float>::max();
        for (auto* n : others)
            if (n->editorPosition.x >= from.getRight())
                nearest = juce::jmin (nearest, n->editorPosition.x);
        const float by = roughBounds (fresh).getRight() + space - nearest;
        if (nearest < std::numeric_limits<float>::max() && by > 0.0f)
        {
            for (auto& n : graph.getNodes())
                if (n.get() != &fresh && n->editorPosition.x >= from.getRight())
                    n->editorPosition.x += by;
            for (auto& box : graph.voiceBoxes)
            {
                if (box.bounds.getX() >= from.getRight())
                    box.bounds.translate (by, 0.0f);
                else if (box.bounds.getRight() > from.getRight())
                    box.bounds.setWidth (box.bounds.getWidth() + by);
            }
        }
    }

    const auto belongsIn = [&] (const NodeGraph::VoiceBox& box) { return perNote && box.bounds.contains (corner (source)); };
    for (int tries = 0; tries < 8; ++tries)
    {
        moveClear (fresh, others);
        const auto wrong = std::find_if (graph.voiceBoxes.begin(), graph.voiceBoxes.end(), [&] (const auto& box)
        {
            return box.bounds.contains (corner (fresh)) && ! belongsIn (box);
        });
        if (wrong == graph.voiceBoxes.end())
            break;
        fresh.editorPosition.y = wrong->bounds.getBottom() + gap;
    }
    for (auto& box : graph.voiceBoxes)
        if (belongsIn (box) && ! box.bounds.contains (corner (fresh)))
            box.bounds = box.bounds.getUnion (roughBounds (fresh).expanded (gap * 0.5f));

    keepOnCanvas (graph);
}

void placeBefore (NodeGraph& graph, const std::vector<Node*>& chain, const Node& target, const Node* source, bool inBox)
{
    if (chain.empty())
        return;
    const auto space = gap * 1.5f;
    const auto isNew = [&chain] (const Node* n) { return std::find (chain.begin(), chain.end(), n) != chain.end(); };
    const auto isIn = [] (const NodeGraph::VoiceBox& box, const Node& n) { return box.bounds.contains (n.editorPosition + juce::Point<float> (1.0f, 1.0f)); };

    std::vector<std::vector<const Node*>> held; // what each voice box holds, which must stay as it is
    NodeGraph::VoiceBox* home = nullptr;
    for (auto& box : graph.voiceBoxes)
    {
        auto& nodes = held.emplace_back();
        for (auto* n : graph.nodesInVoiceBox (box))
            if (! isNew (n))
                nodes.push_back (n);
        if (inBox && home == nullptr && isIn (box, target))
            home = &box;
    }

    float left = target.editorPosition.x;
    for (auto n = chain.rbegin(); n != chain.rend(); ++n)
    {
        left -= space + roughSize (**n).x;
        (*n)->editorPosition.x = left;
    }

    // Room for them, in front of what feeds them.
    if (source != nullptr && source->editorPosition.x < target.editorPosition.x)
    {
        const float from = source->editorPosition.x;
        const float by = roughBounds (*source).getRight() + space + (home != nullptr && ! isIn (*home, *source) ? gap : 0.0f) - left;
        if (by > 0.0f)
        {
            for (size_t i = 0; i < graph.voiceBoxes.size(); ++i)
            {
                auto& box = graph.voiceBoxes[i];
                const auto moves = [from] (const Node* n) { return n->editorPosition.x <= from; };
                if (box.bounds.getRight() <= roughBounds (*source).getRight() || (! held[i].empty() && std::all_of (held[i].begin(), held[i].end(), moves)))
                    box.bounds.translate (-by, 0.0f);
                else if (std::any_of (held[i].begin(), held[i].end(), moves))
                    box.bounds.setLeft (box.bounds.getX() - by);
            }
            for (auto& n : graph.getNodes())
                if (! isNew (n.get()) && n->editorPosition.x <= from)
                    n->editorPosition.x -= by;
        }
    }

    // What they have to be clear of.
    std::vector<juce::Rectangle<float>> taken;
    for (auto& n : graph.getNodes())
        if (! isNew (n.get()))
            taken.push_back (roughBounds (*n));
    for (auto& box : graph.voiceBoxes)
        if (&box != home)
            taken.push_back (box.bounds);
    for (auto& n : graph.getNodes())
        for (size_t i = 0; i < n->inputs.size(); ++i)
        {
            const auto* from = n->inputs[i]->mode.load() == InputSourceMode::connection ? n->inputs[i]->sourceNode.load() : nullptr;
            if (from == nullptr || isNew (n.get()) || isNew (from))
                continue;
            const auto socketY = [] (const Node& node, int index) { return node.editorPosition.y + 48.0f + 20.0f * (float) index; };
            const juce::Point<float> a (roughBounds (*from).getRight(), socketY (*from, n->inputs[i]->sourceOutputIndex.load()));
            const juce::Point<float> b (n->editorPosition.x, socketY (*n, (int) i));
            const float reach = juce::jmax (40.0f, 0.5f * std::abs (b.x - a.x)); // as the canvas curves them
            for (float t = 0.0f; t <= 1.0f; t += 0.03125f)
            {
                const float u = 1.0f - t, p0 = u * u * u, p1 = 3.0f * u * u * t, p2 = 3.0f * u * t * t, p3 = t * t * t;
                taken.push_back (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ p0 * a.x + p1 * (a.x + reach) + p2 * (b.x - reach) + p3 * b.x,
                                                                                  (p0 + p1) * a.y + (p2 + p3) * b.y }));
            }
        }

    juce::Rectangle<float> area (left, target.editorPosition.y, target.editorPosition.x - space - left, 0.0f);
    for (auto* n : chain)
        area.setHeight (juce::jmax (area.getHeight(), roughSize (*n).y));
    for (bool moved = true; moved;)
    {
        moved = false;
        for (auto& other : taken)
            if (area.expanded (gap * 0.25f).intersects (other))
            {
                area.setY (other.getBottom() + gap * 0.5f);
                moved = true;
            }
    }
    for (auto* n : chain)
        n->editorPosition.y = area.getY();

    if (home != nullptr)
    {
        home->bounds = home->bounds.getUnion (area.expanded (gap * 0.5f));
        const auto& kept = held[(size_t) (home - graph.voiceBoxes.data())];
        for (auto& n : graph.getNodes())
            if (! isNew (n.get()) && NodeGraph::canPlayPerNote (*n) && isIn (*home, *n) && std::find (kept.begin(), kept.end(), n.get()) == kept.end())
            {
                std::vector<const Node*> others;
                for (auto& other : graph.getNodes())
                    if (other != n)
                        others.push_back (other.get());
                n->editorPosition.y = home->bounds.getBottom() + gap;
                moveClear (*n, others);
            }
    }
    keepOnCanvas (graph);
}

void placeUnder (NodeGraph& graph, Node& fresh, float x)
{
    float bottom = std::numeric_limits<float>::lowest();
    for (const auto& n : graph.getNodes())
        if (n.get() != &fresh)
            bottom = juce::jmax (bottom, roughBounds (*n).getBottom());
    for (const auto& box : graph.voiceBoxes)
        bottom = juce::jmax (bottom, box.bounds.getBottom());

    if (graph.getNodes().size() > 1)
        fresh.editorPosition = { x, bottom + gap * 1.5f };
    keepOnCanvas (graph);
}

void fitVoiceBoxes (NodeGraph& graph, const juce::var& text)
{
    auto* boxes = text.getProperty ("voiceboxes", juce::var()).getArray();
    if (boxes == nullptr)
        return;

    std::vector<juce::Rectangle<float>> taken;

    for (auto& boxVar : *boxes)
    {
        const auto id = boxVar.getProperty ("id", juce::var()).toString();
        const auto box = std::find_if (graph.voiceBoxes.begin(), graph.voiceBoxes.end(), [&id] (auto& b) { return b.id == id; });
        auto* ids = boxVar.getProperty ("nodes", juce::var()).getArray();
        if (box == graph.voiceBoxes.end() || ids == nullptr)
            continue;

        std::vector<Node*> wanted;
        for (auto& nodeId : *ids)
            if (auto* n = graph.findNode (nodeId.toString()); n != nullptr && NodeGraph::canPlayPerNote (*n))
                wanted.push_back (n);

        auto inside = graph.nodesInVoiceBox (*box);
        const bool already = inside.size() == wanted.size()
                             && std::all_of (wanted.begin(), wanted.end(), [&inside] (Node* n) { return std::find (inside.begin(), inside.end(), n) != inside.end(); });

        if (! already && ! wanted.empty())
        {
            const auto frame = [&wanted]
            {
                auto area = roughBounds (*wanted.front());
                for (auto* n : wanted)
                    area = area.getUnion (roughBounds (*n));
                return area.expanded (gap, gap).withTop (area.getY() - gap * 1.5f); // its title bar is at the top
            };

            // Below any box before this one, so that no node is in two.
            for (auto& other : taken)
                if (const auto area = frame(); area.intersects (other))
                    for (auto* n : wanted)
                        n->editorPosition.y += other.getBottom() + gap - area.getY();

            box->bounds = frame();

            // What isn't meant to be in it goes underneath.
            std::vector<const Node*> outside;
            for (auto& n : graph.getNodes())
                if (! box->bounds.intersects (roughBounds (*n)))
                    outside.push_back (n.get());
            for (auto& n : graph.getNodes())
            {
                if (std::find (wanted.begin(), wanted.end(), n.get()) != wanted.end() || ! box->bounds.intersects (roughBounds (*n)))
                    continue;
                n->editorPosition.y = box->bounds.getBottom() + gap;
                moveClear (*n, outside);
                outside.push_back (n.get());
            }
        }
        taken.push_back (box->bounds);
    }
}

void keepOnCanvas (NodeGraph& graph)
{
    const juce::Rectangle<float> canvas (0.0f, 0.0f, canvasWorldExtent, canvasWorldExtent);
    const auto& nodes = graph.getNodes();
    for (auto& n : nodes)
        if (! std::isfinite (n->editorPosition.x) || ! std::isfinite (n->editorPosition.y))
            n->editorPosition = { canvasWorldCenter, canvasWorldCenter };

    if (std::all_of (nodes.begin(), nodes.end(), [&canvas] (const auto& n) { return canvas.contains (roughBounds (*n)); }))
        return;

    auto all = roughBounds (*nodes.front());
    for (auto& n : nodes)
        all = all.getUnion (roughBounds (*n));

    const juce::Point<float> offset (std::round (canvasWorldCenter - all.getCentreX()), std::round (canvasWorldCenter - all.getCentreY()));
    for (auto& n : nodes)
        n->editorPosition += offset;
    for (auto& box : graph.voiceBoxes)
        box.bounds += offset;
}

} // namespace gallium
